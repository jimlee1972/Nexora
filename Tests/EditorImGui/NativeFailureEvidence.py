"""Best-effort private native acceptance evidence; never changes an acceptance result."""
import json
import os
from pathlib import Path
import subprocess
import sys
import time


def _warn(error):
    try:
        print('Native failure evidence:', error, file=sys.stderr)
    except Exception:
        pass


def _write(path, value):
    path = Path(path)
    temporary = path.with_suffix(path.suffix + '.tmp')
    temporary.write_text(json.dumps(value, indent=2) + '\n')
    temporary.replace(path)


def _stat(path):
    fields = path.read_text().rsplit(') ', 1)[1].split()
    return dict(state=fields[0], parent=int(fields[1]), user_ticks=int(fields[11]),
                system_ticks=int(fields[12]), start_ticks=int(fields[19]))


def process_snapshot(process):
    """Read only the owning process and bounded, identity-checked descendants; no signals."""
    result = dict(pid=process.pid if process else None, monotonic=time.monotonic())
    try:
        result['exit_before_cleanup'] = process.poll() if process else None
        if process is None or result['exit_before_cleanup'] is not None:
            return result
        root = Path('/proc') / str(process.pid)
        uid = root.stat().st_uid
        if uid != os.getuid():
            result['unavailable'] = 'Owning process UID changed'
            return result
        identity = _stat(root / 'stat')
        result.update(identity, uid=uid, descendants=[], threads=[], pipe_bytes={})
        with (root / 'cmdline').open('rb') as stream:
            command = stream.read(4097)
        result.update(command=command[:4096].replace(b'\0', b' ').decode(errors='replace'),
                      command_truncated=len(command) > 4096)
        # PPid includes children spawned by any native worker thread, not just its leader.
        pids = [p for p in Path('/proc').iterdir() if p.name.isdigit()]
        result['process_scan_truncated'] = len(pids) > 4096
        known = {}
        for path in pids[:4096]:
            try:
                if path.stat().st_uid == uid:
                    known[int(path.name)] = _stat(path / 'stat')
            except (OSError, ValueError, IndexError):
                pass
        owned = {process.pid}
        for _ in range(8):
            children = [pid for pid, row in known.items()
                        if row['parent'] in owned and pid not in owned]
            if not children:
                break
            for pid in children:
                if len(result['descendants']) >= 64:
                    break
                path = Path('/proc') / str(pid)
                try:
                    current = _stat(path / 'stat')
                    if (path.stat().st_uid != uid or
                            current['start_ticks'] != known[pid]['start_ticks'] or
                            current['parent'] != known[pid]['parent']):
                        continue
                    with (path / 'cmdline').open('rb') as stream:
                        command = stream.read(4097)
                    result['descendants'].append(dict(pid=pid, uid=uid, **current,
                        command=command[:4096].replace(b'\0', b' ').decode(errors='replace'),
                        command_truncated=len(command) > 4096))
                    owned.add(pid)
                except (OSError, ValueError, IndexError):
                    pass
        for path in list((root / 'task').iterdir())[:64]:
            try:
                result['threads'].append(dict(tid=int(path.name), **_stat(path / 'stat'),
                    wchan=(path / 'wchan').read_text().strip()))
            except (OSError, ValueError, IndexError):
                pass
        import array
        import fcntl
        import termios
        for name in ('stdout', 'stderr'):
            stream = getattr(process, name, None)
            if stream is None:
                continue
            try:
                count = array.array('i', [0])
                fcntl.ioctl(stream.fileno(), termios.FIONREAD, count, True)
                result['pipe_bytes'][name] = count[0]
            except (OSError, ValueError):
                pass
        result['identity_still_matches'] = (root.stat().st_uid == uid and
            _stat(root / 'stat')['start_ticks'] == identity['start_ticks'])
    except Exception as error:
        result['unavailable'] = str(error)
    return result


def _window_snapshot(display_name):
    import ctypes
    x = ctypes.CDLL('libX11.so.6')
    ptr, win = ctypes.c_void_p, ctypes.c_ulong

    class Attributes(ctypes.Structure):
        _fields_ = [('x', ctypes.c_int), ('y', ctypes.c_int), ('width', ctypes.c_int),
            ('height', ctypes.c_int), ('border_width', ctypes.c_int), ('depth', ctypes.c_int),
            ('visual', ptr), ('root', win), ('window_class', ctypes.c_int),
            ('bit_gravity', ctypes.c_int), ('win_gravity', ctypes.c_int),
            ('backing_store', ctypes.c_int), ('backing_planes', ctypes.c_ulong),
            ('backing_pixel', ctypes.c_ulong), ('save_under', ctypes.c_int),
            ('colormap', ctypes.c_ulong), ('map_installed', ctypes.c_int),
            ('map_state', ctypes.c_int), ('all_event_masks', ctypes.c_long),
            ('your_event_mask', ctypes.c_long), ('do_not_propagate_mask', ctypes.c_long),
            ('override_redirect', ctypes.c_int), ('screen', ptr)]

    x.XOpenDisplay.argtypes, x.XOpenDisplay.restype = [ctypes.c_char_p], ptr
    x.XDefaultRootWindow.argtypes, x.XDefaultRootWindow.restype = [ptr], win
    x.XQueryTree.argtypes = [ptr, win, ctypes.POINTER(win), ctypes.POINTER(win),
        ctypes.POINTER(ctypes.POINTER(win)), ctypes.POINTER(ctypes.c_uint)]
    x.XFetchName.argtypes = [ptr, win, ctypes.POINTER(ctypes.c_char_p)]
    x.XGetWindowAttributes.argtypes = [ptr, win, ctypes.POINTER(Attributes)]
    x.XFree.argtypes, x.XSync.argtypes, x.XCloseDisplay.argtypes = [ptr], [ptr, ctypes.c_int], [ptr]
    x.XSetErrorHandler.argtypes, x.XSetErrorHandler.restype = [ptr], ptr
    result = dict(monotonic=time.monotonic(), windows=[], query_errors=[])
    handler = ctypes.CFUNCTYPE(ctypes.c_int, ptr, ptr)(
        lambda _display, _event: result['query_errors'].append('Window changed during query') or 0)
    previous = x.XSetErrorHandler(ctypes.cast(handler, ptr))
    display = None
    try:
        display = x.XOpenDisplay(display_name.encode())
        result['display_opened'] = bool(display)
        if not display:
            return result

        def visit(window, depth):
            if depth > 4 or len(result['windows']) >= 64:
                return
            row = dict(window=int(window))
            name, attributes = ctypes.c_char_p(), Attributes()
            if x.XFetchName(display, window, ctypes.byref(name)) and name:
                row['name'] = name.value.decode(errors='replace')[:1024]
                x.XFree(name)
            if x.XGetWindowAttributes(display, window, ctypes.byref(attributes)):
                row.update(map_state=attributes.map_state,
                           geometry=[attributes.x, attributes.y, attributes.width, attributes.height])
            result['windows'].append(row)
            root, parent, children, count = win(), win(), ctypes.POINTER(win)(), ctypes.c_uint()
            if x.XQueryTree(display, window, ctypes.byref(root), ctypes.byref(parent),
                            ctypes.byref(children), ctypes.byref(count)):
                try:
                    for index in range(min(count.value, 64)):
                        visit(children[index], depth + 1)
                finally:
                    if children:
                        x.XFree(children)
        visit(x.XDefaultRootWindow(display), 0)
        x.XSync(display, False)
    finally:
        if display:
            x.XCloseDisplay(display)
        x.XSetErrorHandler(previous)
    return result


def retain_startup_failure(process, environment, directory):
    """Called only after the original window deadline; late windows never become success."""
    try:
        directory = Path(directory)
        stem = f'startup-failure-{process.pid if process else 0}-{time.time_ns()}'
        path = directory / (stem + '.json')
        value = dict(observed_after_original_failure=True, process=process_snapshot(process))
        _write(path, value)
        window_path = directory / (stem + '-windows.json')
        try:
            completed = subprocess.run([sys.executable, str(Path(__file__).resolve()), '--x11',
                environment['DISPLAY'], str(window_path)], env=environment,
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=1)
            value['x11_returncode'] = completed.returncode
            if completed.returncode == 0:
                value['x11'] = json.loads(window_path.read_text())
        except (OSError, ValueError, subprocess.TimeoutExpired) as error:
            value['x11_unavailable'] = str(error)
        _write(path, value)
    except Exception as error:
        _warn(error)


class MotionEvidence:
    def __init__(self):
        self.current = None
        self.before = self.last = None

    def begin(self, cycle, deadline):
        self.current = dict(cycle=cycle, started=deadline - 3, deadline=deadline,
                            pixel_calls=0, max_readback_seconds=0)
        self.before = self.last = None

    def mark(self, phase):
        self.current[phase] = time.monotonic()

    def baseline(self, pixels, viewport):
        self.before = pixels
        self.current['pointer_target_viewport'] = list(viewport)
        self.mark('before_finished')

    def changed(self, read, before):
        started = time.monotonic()
        actual = read()
        finished = time.monotonic()
        self.last = actual
        changed = actual != before
        value = self.current
        value['pixel_calls'] += 1
        value.setdefault('first_probe_started', started)
        value.setdefault('first_probe_finished', finished)
        value.update(last_probe_started=started, last_probe_finished=finished,
                     last_probe_changed=changed,
                     max_readback_seconds=max(value['max_readback_seconds'], finished - started))
        if changed:
            value.setdefault('first_changed_probe_finished', finished)
        return changed

    def retain(self, directory, cycle):
        try:
            if self.current is None or self.current['cycle'] != cycle:
                return dict(available=False, reason='No motion observation in failing cycle')
            result = dict(self.current)
            for name, pixels in [('game-before.rgb', self.before), ('game-last-probe.rgb', self.last)]:
                if pixels is not None:
                    data = bytes(pixels)
                    (Path(directory) / name).write_bytes(data)
                    result[name] = dict(bytes=len(data), pixel_format='RGB center samples, stride3')
            return result
        except Exception as error:
            _warn(error)
            return dict(unavailable=str(error))


if __name__ == '__main__':
    if len(sys.argv) != 4 or sys.argv[1] != '--x11':
        raise SystemExit('usage: NativeFailureEvidence.py --x11 DISPLAY OUTPUT')
    _write(Path(sys.argv[3]), _window_snapshot(sys.argv[2]))
