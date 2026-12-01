#!/usr/bin/env python3
"""Contain one Linux native fixture's descendants, including detached compiler groups."""
import argparse
import ctypes
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import time


def process(pid):
    path = Path('/proc') / str(pid)
    try:
        stat = (path / 'stat').read_text().rsplit(') ', 1)[1].split()
        uid = int(next(line for line in (path / 'status').read_text().splitlines()
                       if line.startswith('Uid:')).split()[1])
        return dict(pid=int(pid), parent=int(stat[1]), state=stat[0], start=int(stat[19]),
                    uid=uid, name=(path / 'comm').read_text().strip())
    except (OSError, ValueError, IndexError, StopIteration):
        return None


def descendants():
    values = [process(p.name) for p in Path('/proc').glob('[0-9]*')]
    values = [v for v in values if v and v['uid'] == os.getuid()]
    owned = {os.getpid()}
    changed = True
    while changed:
        changed = False
        for value in values:
            if value['parent'] in owned and value['pid'] not in owned:
                owned.add(value['pid'])
                changed = True
    return [v for v in values if v['pid'] in owned and v['pid'] != os.getpid()]


def reap_adopted(root_pid):
    for value in descendants():
        if value['parent'] == os.getpid() and value['pid'] != root_pid:
            try:
                os.waitpid(value['pid'], os.WNOHANG)
            except ChildProcessError:
                pass


def live_descendants(root_pid):
    reap_adopted(root_pid)
    return [v for v in descendants() if v['state'] != 'Z']


def signal_owned(value, number):
    current = process(value['pid'])
    if current and current['start'] == value['start'] and current['uid'] == value['uid']:
        try:
            os.kill(value['pid'], number)
        except ProcessLookupError:
            pass


def cleanup(root_pid):
    initial = live_descendants(root_pid)
    for value in initial:
        signal_owned(value, signal.SIGTERM)
    until = time.monotonic() + 1
    while live_descendants(root_pid) and time.monotonic() < until:
        time.sleep(.025)
    # Re-snapshot adopted children: a terminating parent may have spawned another owned child.
    until = time.monotonic() + 2
    while True:
        remaining = live_descendants(root_pid)
        if not remaining or time.monotonic() >= until:
            break
        for value in remaining:
            signal_owned(value, signal.SIGKILL)
        time.sleep(.025)
    return initial, live_descendants(root_pid)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--receipt-dir', required=True)
    parser.add_argument('--name', default='native')
    parser.add_argument('command', nargs=argparse.REMAINDER)
    args = parser.parse_args()
    command = args.command[1:] if args.command[:1] == ['--'] else args.command
    if not command or not re.fullmatch(r'[A-Za-z0-9_.-]+', args.name):
        parser.error('a command and a simple receipt name are required')
    if sys.platform != 'linux':
        parser.error('native process scope requires Linux')
    directory = Path(args.receipt_dir)
    directory.mkdir(parents=True, exist_ok=True)
    receipt = directory / f'{args.name}-{time.time_ns()}-{os.getpid()}.json'
    libc = ctypes.CDLL(None, use_errno=True)
    # Unprivileged, local to this supervisor; orphaned grandchildren reparent here, not to PID 1.
    if libc.prctl(36, 1, 0, 0, 0) != 0:  # PR_SET_CHILD_SUBREAPER
        raise OSError(ctypes.get_errno(), 'cannot establish native child subreaper')
    requested = []

    def interrupted(number, _frame):
        if not requested:
            requested.append(number)

    for number in (signal.SIGINT, signal.SIGTERM):
        signal.signal(number, interrupted)
    child = None
    original = None
    error = None
    leftovers = []
    survivors = []
    try:
        # Inherit argv, environment, working directory and both output streams unchanged.
        child = subprocess.Popen(command)
        while child.poll() is None and not requested:
            time.sleep(.05)
        original = child.poll()
        if not requested:
            until = time.monotonic() + .25
            while live_descendants(child.pid) and time.monotonic() < until:
                time.sleep(.025)
        leftovers = live_descendants(child.pid)
    except Exception as failure:
        error = repr(failure)
    finally:
        found, survivors = cleanup(child.pid if child else None)
        if not leftovers:
            leftovers = found
        if child:
            polled = child.poll()
            if polled is None and not survivors:
                original = child.wait(timeout=1)
            elif original is None:
                original = polled
        reap_adopted(child.pid if child else None)
        if requested:
            result = 128 + requested[0]
        elif error or survivors or original is None:
            result = 1
        elif original:
            result = 128 - original if original < 0 else original
        else:
            result = 1 if leftovers else 0
        proof = dict(name=args.name, original_exit=original, exit_code=result,
                     interrupted=requested[0] if requested else None, error=error,
                     leftover_descendants=leftovers, cleanup_survivors=survivors,
                     ownership='Linux subreaper descendants; PID/starttime/UID checked per signal')
        receipt.write_text(json.dumps(proof, indent=2) + '\n')
        print(f'Native process scope: {args.name} original={original} '
              f'leftovers={len(leftovers)} survivors={len(survivors)} exit={result}',
              file=sys.stderr, flush=True)
    return result


if __name__ == '__main__':
    sys.exit(main())
