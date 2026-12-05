"""Bounded Linux compiler ownership observations and pure native-close receipt checks."""
import hashlib
import os
from pathlib import Path
import re
import time

MAX_COMMAND = 128 * 1024
MAX_PROCESSES = 4096
MAX_CHAIN = 9
LIVE = {'R', 'S', 'D'}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def identity(value):
    return tuple(value[key] for key in ('pid', 'start', 'uid', 'parent'))


def read_identity(pid):
    root = Path('/proc') / str(pid)
    try:
        fields = (root / 'stat').read_text().rsplit(') ', 1)[1].split()
        uid = int(next(line.split()[1] for line in (root / 'status').read_text().splitlines()
                       if line.startswith('Uid:')))
        return dict(pid=int(pid), state=fields[0], parent=int(fields[1]),
                    start=int(fields[19]), uid=uid)
    except (OSError, ValueError, IndexError, StopIteration):
        return None


def read_process(pid):
    """Read only an owned process; reject reuse or reparenting while collecting argv."""
    root = Path('/proc') / str(pid)
    try:
        before = read_identity(pid)
        if before is None or before['state'] not in LIVE:
            return None
        with (root / 'cmdline').open('rb') as stream:
            data = stream.read(MAX_COMMAND + 1)
        if not data or len(data) > MAX_COMMAND or not data.endswith(b'\0'):
            return None
        executable = os.readlink(root / 'exe')
        after = read_identity(pid)
        if after is None or identity(before) != identity(after) or after['state'] not in LIVE:
            return None
        return dict(after, executable=executable,
                    argv=[part.decode('utf-8') for part in data[:-1].split(b'\0')])
    except (OSError, ValueError, IndexError, StopIteration, UnicodeError):
        return None


def validate_chain(chain, editor_identity, editor_executable, zig_executable):
    require(isinstance(editor_identity, dict) and all(type(editor_identity.get(k)) is int and
            editor_identity[k] >= 0 for k in ('pid', 'parent', 'start', 'uid')),
            'owning Editor identity required')
    require(editor_identity['pid'] > 0 and editor_identity['start'] > 0 and
            editor_identity.get('state') in LIVE, 'live owning Editor required')
    require(isinstance(chain, list) and 2 <= len(chain) <= MAX_CHAIN,
            'complete Editor-to-compiler ancestry required')
    seen = set()
    for row in chain:
        require(isinstance(row, dict) and all(type(row.get(k)) is int and row[k] >= 0
                for k in ('pid', 'parent', 'start', 'uid')), 'invalid process identity')
        require(row['pid'] > 0 and row['start'] > 0 and row['pid'] not in seen,
                'duplicate or missing process identity')
        seen.add(row['pid'])
        require(row.get('state') in LIVE and row['uid'] == editor_identity['uid'],
                'dead, stopped or foreign process')
        require(isinstance(row.get('executable'), str) and row['executable'].startswith('/')
                and isinstance(row.get('argv'), list) and row['argv'] and
                all(isinstance(arg, str) and '\0' not in arg for arg in row['argv']) and
                sum(len(arg.encode('utf-8')) + 1 for arg in row['argv']) <= MAX_COMMAND,
                'missing or unbounded executable/argv observation')
    require(identity(chain[0]) == identity(editor_identity) and
            chain[0]['executable'] == editor_executable, 'owning Editor identity changed')
    for parent, child in zip(chain, chain[1:]):
        require(child['parent'] == parent['pid'] and child['start'] >= parent['start'],
                'broken or reused compiler ancestry')
    compiler = chain[-1]
    require(compiler['executable'] == zig_executable and len(compiler['argv']) >= 3 and
            compiler['argv'][1] == 'build-lib', 'actual configured Zig library compiler required')
    sources = [arg.removeprefix('-Mgame=') for arg in compiler['argv'] if arg.startswith('-Mgame=')]
    require(len(sources) == 1 and sources[0].startswith('/') and
            sources[0].endswith('/source/Scripts/game.zig'), 'canonical SDK source snapshot required')
    return sources[0]


def observe_compiler(editor_identity, editor_executable, zig_executable, source_sha256):
    """Observe actual owned Zig build-lib and recheck the full chain after hashing its source."""
    paths = list(Path('/proc').glob('[0-9]*'))
    require(len(paths) <= MAX_PROCESSES, 'process observation inventory truncated')
    records = {}
    for path in paths:
        row = read_identity(int(path.name))
        if row and row['uid'] == editor_identity['uid']:
            records[row['pid']] = row
    owned = {editor_identity['pid']}
    for _ in range(MAX_CHAIN - 1):
        children = {row['pid'] for row in records.values() if row['parent'] in owned}
        if children <= owned:
            break
        owned.update(children)
    require(len(owned) <= 64, 'owned process observation truncated')
    for pid in owned - {editor_identity['pid']}:
        leaf = read_process(pid)
        if leaf is None:
            continue
        if leaf['executable'] != zig_executable:
            continue
        chain, current = [], leaf
        for _ in range(MAX_CHAIN):
            chain.append(current)
            if current['pid'] == editor_identity['pid']:
                break
            current = read_process(current['parent']) if current['parent'] in owned else None
            if current is None:
                break
        chain.reverse()
        try:
            source = validate_chain(chain, editor_identity, editor_executable, zig_executable)
            with Path(source).open('rb') as stream:
                content = stream.read(1024 * 1024 + 1)
            if len(content) > 1024 * 1024 or hashlib.sha256(content).hexdigest() != source_sha256:
                continue
            rechecked = [read_process(row['pid']) for row in chain]
            if any(row is None or identity(row) != identity(old)
                   for row, old in zip(rechecked, chain)):
                continue
            validate_chain(rechecked, editor_identity, editor_executable, zig_executable)
            return dict(chain=rechecked, editor_identity=editor_identity,
                        editor_executable=editor_executable, zig_executable=zig_executable,
                        compiled_script_sha256=source_sha256, observed_monotonic_ns=time.monotonic_ns())
        except (OSError, ValueError):
            continue
    return None


def verify_close_receipt(value):
    require(isinstance(value, dict), 'native-close object required')
    require(type(value.get('schema')) is int and value['schema'] == 1 and
            value.get('passed') is True and 'failure' not in value,
            'successful complete native-close receipt required')
    require(value.get('cleanup_errors') == [], 'native close cleanup errors')
    require(value.get('scope') == 'native Editor close while canonical SDK compiler alive' and
            value.get('actions') == ['launch-play', 'save-generation-1', 'WM_DELETE_WINDOW'],
            'native close without a preceding Stop required')
    require(value.get('exit_reason') == 'native-close' and type(value.get('editor_exit')) is int and
            value['editor_exit'] == 0 and value.get('compiler_live_after_editor_exit') is False,
            'graceful native Editor/compiler shutdown required')
    live = value.get('initial_live', {})
    require(isinstance(live, dict) and all(type(live.get(k)) is int for k in
            ('code', 'accepted', 'ticks', 'generation')) and live['code'] == live['accepted'] == 0
            and live['ticks'] > 0 and live['generation'] == 1,
            'initial admitted and dispatched SDK generation required')
    require(value.get('admissions_before_close') == value.get('admissions_after_close') == [['1', '1']]
            and value.get('late_generation_dispatched') is False, 'late candidate admission/dispatch')
    before, expected, after = [value.get(k) for k in
                               ('authored_before_edit', 'authored_expected', 'authored_after_close')]
    for hashes in (before, expected, after):
        require(isinstance(hashes, dict) and hashes and all(isinstance(k, str) and
                isinstance(v, str) and re.fullmatch('[0-9a-f]{64}', v) for k,v in hashes.items()),
                'complete authored-file hashes required')
    require(before.keys() == expected.keys() and expected == after and
            [key for key in before if before[key] != expected[key]] == ['Scripts/game.zig'],
            'saved edit or native close changed other authored files')
    sample = value.get('compiler', {})
    require(isinstance(sample, dict) and {'chain','editor_identity','editor_executable',
            'zig_executable','compiled_script_sha256','observed_monotonic_ns'} <= sample.keys(),
            'actual compiler observation required')
    validate_chain(sample['chain'], sample['editor_identity'], sample['editor_executable'],
                   sample['zig_executable'])
    require(sample['compiled_script_sha256'] == expected['Scripts/game.zig'],
            'compiler did not consume the saved newer source')
    observed, close, exited = [value.get(k) if k != 'observed_monotonic_ns' else sample.get(k)
                              for k in ('observed_monotonic_ns', 'close_requested_monotonic_ns',
                                        'editor_exited_monotonic_ns')]
    require(all(type(n) is int and n > 0 for n in (observed, close, exited)) and
            0 <= close-observed <= 500_000_000 and 0 <= exited-close <= 15_000_000_000,
            'stale pre-close compiler sample or unbounded native close')
