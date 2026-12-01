#!/usr/bin/env python3
"""Actual detached processes, exit statuses and an unrelated sibling, not mocked /proc data."""
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import unittest

RUNNER = Path(__file__).with_name('NativeProcessScope.py')


def alive(pid):
    try:
        return Path(f'/proc/{pid}/stat').read_text().rsplit(') ', 1)[1].split()[0] != 'Z'
    except FileNotFoundError:
        return False


class ProcessScopeTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='nexora-native-process-scope-')
        self.root = Path(self.temporary.name)
        self.processes = []
        self.sibling = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(60)'])

    def tearDown(self):
        for process in self.processes + [self.sibling]:
            if process.poll() is None:
                process.kill()
            process.communicate(timeout=5)
        # A broken supervisor must not make its own integration test leak detached children.
        for pid, start in self.identities():
            try:
                path = Path(f'/proc/{pid}')
                current = path.joinpath('stat').read_text().rsplit(') ', 1)[1].split()
                if int(current[19]) == start and path.stat().st_uid == os.getuid():
                    os.kill(pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            except FileNotFoundError:
                pass
        self.temporary.cleanup()

    def identities(self):
        path = self.root / 'ids'
        return [tuple(map(int, value.split(':'))) for value in path.read_text().split()] if path.exists() else []

    def invoke(self, code):
        process = subprocess.Popen(
            [sys.executable, str(RUNNER), '--receipt-dir', str(self.root / 'receipts'),
             '--', sys.executable, '-c', code], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.processes.append(process)
        return process

    def proof(self, process):
        stdout, stderr = process.communicate(timeout=8)
        receipts = list((self.root / 'receipts').glob('*.json'))
        self.assertEqual(len(receipts), 1, stderr)
        proof = json.loads(receipts[0].read_text())
        self.assertEqual(proof['cleanup_survivors'], [])
        self.assertIsNone(self.sibling.poll(), 'supervisor killed an unrelated same-name sibling')
        return stdout, proof

    def wait_for_ids(self):
        until = time.monotonic() + 4
        while time.monotonic() < until:
            if (self.root / 'ready').exists():
                return [pid for pid, _ in self.identities()]
            time.sleep(.01)
        self.fail('actual detached child did not become ready')

    def leaking_program(self, status, nested=False, wait=False):
        record = ("start=Path(f'/proc/{os.getpid()}/stat').read_text().rsplit(') ',1)[1].split()[19]; "
                  "(p/'ids').open('a').write(str(os.getpid())+':'+start+' '); ")
        child = ('import os,time; from pathlib import Path; '
                 f'p=Path({str(self.root)!r}); '
                 + record +
                 "(p/'ready').write_text('ready'); time.sleep(60)")
        if nested:
            child = ('import os,subprocess,sys,time; from pathlib import Path; '
                     f'p=Path({str(self.root)!r}); '
                     + record +
                     f'subprocess.Popen([sys.executable,"-c",{child!r}],start_new_session=True); '
                     'time.sleep(60)')
        return ('import os,subprocess,sys,time; from pathlib import Path; '
                f'p=Path({str(self.root)!r}); '
                f'subprocess.Popen([sys.executable,"-c",{child!r}],start_new_session=True); '
                '\nwhile not (p/"ready").exists(): time.sleep(.01)\n'
                + ('time.sleep(60)\n' if wait else f'os._exit({status})\n'))

    def test_clean_exit_and_output(self):
        process = self.invoke('print("real fixture output")')
        stdout, proof = self.proof(process)
        self.assertEqual(stdout, b'real fixture output\n')
        self.assertEqual(process.returncode, 0)
        self.assertEqual(proof['original_exit'], 0)
        self.assertEqual(proof['leftover_descendants'], [])

    def test_nonzero_exit_preserved_and_detached_child_cleaned(self):
        process = self.invoke(self.leaking_program(7))
        ids = self.wait_for_ids()
        _, proof = self.proof(process)
        self.assertEqual(process.returncode, 7)
        self.assertEqual(proof['original_exit'], 7)
        self.assertTrue(proof['leftover_descendants'])
        self.assertTrue(all(not alive(pid) for pid in ids))
        self.assertTrue(all(not Path(f'/proc/{pid}').exists() for pid in ids), 'owned zombies were not reaped')

    def test_leaked_success_fails_and_nested_detached_children_are_cleaned(self):
        process = self.invoke(self.leaking_program(0, nested=True))
        ids = self.wait_for_ids()
        self.assertEqual(len(ids), 2)
        _, proof = self.proof(process)
        self.assertEqual(proof['original_exit'], 0)
        self.assertEqual(process.returncode, 1)
        self.assertTrue(all(not alive(pid) for pid in ids))
        self.assertTrue(all(not Path(f'/proc/{pid}').exists() for pid in ids), 'owned zombies were not reaped')

    def test_sigterm_drains_live_root_and_detached_descendants(self):
        process = self.invoke(self.leaking_program(0, nested=True, wait=True))
        ids = self.wait_for_ids()
        process.send_signal(signal.SIGTERM)
        _, proof = self.proof(process)
        self.assertEqual(process.returncode, 128 + signal.SIGTERM)
        self.assertEqual(proof['interrupted'], signal.SIGTERM)
        self.assertTrue(all(not alive(pid) for pid in ids))
        self.assertTrue(all(not Path(f'/proc/{pid}').exists() for pid in ids), 'owned zombies were not reaped')


if __name__ == '__main__':
    unittest.main()
