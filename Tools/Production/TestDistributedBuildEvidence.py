#!/usr/bin/env python3
"""Pure mock/SQLite guards; never starts a worker, service or cook command."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import io
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
import unittest
from unittest import mock

from DistributedBuildFailureEvidence import FailureEvidence, MAX_REPORT, MAX_ROWS, MAX_STREAM
import TestDistributedBuild as driver
import TestSharedDdc as shared


class EvidenceTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.fixture = self.root / 'fixture'
        self.fixture.mkdir()
        self.token = '0123456789abcdef' * 4
        (self.fixture / 'token').write_text(self.token)
        self.evidence = FailureEvidence(self.fixture, output=self.root / 'retained')
        self.patch = mock.patch.object(driver, '_failure_evidence', self.evidence)
        self.patch.start()
        self.addCleanup(self.patch.stop)

    def read(self, path):
        self.assertIsNotNone(path)
        data = path.read_bytes()
        self.assertLessEqual(len(data), MAX_REPORT)
        self.assertNotIn(self.token.encode(), data)
        return json.loads(data)

    def process(self, code=1, stdout='{}', stderr=''):
        return subprocess.CompletedProcess([], code, stdout, stderr)

    def stopped_process(self, code=1):
        process = mock.Mock(returncode=code, pid=os.getpid() + 100)
        process.stderr.fileno.return_value = 17
        return process

    def test_stopped_service_capture_is_bounded_redacted_and_memory_only(self):
        server_token = '1' * 64
        token_file = self.fixture / 'server-token'
        token_file.write_text(server_token)
        payload = (b'x' * (MAX_STREAM - 20) + self.token.encode() + b' ' +
                   server_token.encode() + b' ' + b'f' * 32 + b' ' + b'x' * MAX_STREAM)
        remaining = payload

        def read(descriptor, limit):
            nonlocal remaining
            self.assertEqual(descriptor, 17)
            chunk, remaining = remaining[:limit], remaining[limit:]
            return chunk

        with mock.patch.object(os, 'set_blocking') as mode, mock.patch.object(os, 'read', side_effect=read):
            self.evidence.stopped_service('DistributedBuild.py', token_file, self.stopped_process())
        mode.assert_called_once_with(17, False)
        self.assertFalse(self.evidence.directory.exists())
        cached = self.evidence._last_stopped_service['stderr']['text']
        self.assertNotIn(self.token[:20], cached)
        self.assertNotIn(server_token, cached)
        # Rotating a still-valid fixture token cannot expose a cached older credential.
        (self.fixture / 'token').write_text('e' * 64)
        stopped = self.read(self.evidence.fixture(AssertionError()))['last_stopped_service']
        self.assertEqual(stopped['read_state'], 'bounded')
        self.assertTrue(stopped['stderr']['truncated'])
        text = stopped['stderr']['text']
        self.assertLessEqual(len(text.encode()), MAX_STREAM)
        for secret in (server_token, self.token, 'f' * 32):
            self.assertNotIn(secret, text)

    def test_service_observer_never_reads_live_foreign_or_untrusted_tokens(self):
        foreign = self.root / 'foreign-token'
        foreign.write_text(self.token)
        token = self.fixture / 'token'
        for program, path, process in [
                ('DistributedBuild.py', token, self.stopped_process(None)),
                ('SharedDdc.py', token, self.stopped_process()),
                ('DistributedBuild.py', foreign, self.stopped_process()),
                ('DistributedBuild.py', self.fixture / 'missing', self.stopped_process())]:
            with self.subTest(program=program, path=path), mock.patch.object(os, 'read') as read:
                self.evidence.stopped_service(program, path, process)
                read.assert_not_called()
                self.assertFalse(self.evidence._last_stopped_service['available'])

    def test_stopped_service_would_block_or_unsupported_is_not_empty_success(self):
        token = self.fixture / 'token'
        with mock.patch.object(os, 'set_blocking'), mock.patch.object(os, 'read', side_effect=BlockingIOError):
            self.evidence.stopped_service('DistributedBuild.py', token, self.stopped_process())
        stopped = self.read(self.evidence.fixture(AssertionError()))['last_stopped_service']
        self.assertEqual(stopped['read_state'], 'would-block')
        self.assertFalse(stopped['stderr']['available'])
        with mock.patch.object(os, 'set_blocking', side_effect=OSError('private-data')), \
                mock.patch.object(os, 'read') as read:
            self.evidence.stopped_service('DistributedBuild.py', token, self.stopped_process())
        read.assert_not_called()
        self.assertEqual(self.evidence._last_stopped_service, {'available': False, 'reason': 'OSError'})

    def test_missing_token_at_fixture_reporting_omits_stopped_service(self):
        with mock.patch.object(os, 'set_blocking'), mock.patch.object(os, 'read', side_effect=[b'private-error', b'']):
            self.evidence.stopped_service('DistributedBuild.py', self.fixture / 'token', self.stopped_process())
        (self.fixture / 'token').unlink()
        value = self.read(self.evidence.fixture(AssertionError()))
        self.assertFalse(value['last_stopped_service']['available'])
        self.assertNotIn('private-error', json.dumps(value))

    def test_service_callback_cannot_replace_original_failure_or_teardown(self):
        process = mock.Mock(returncode=0)
        process.poll.return_value = 0
        process.stdout = io.StringIO('{"port":123}\n')
        process.stderr = io.StringIO('')
        events = []
        process.wait.side_effect = lambda **kwargs: events.append(('wait', kwargs))

        def observer(*args):
            events.append(('observer', args[0]))
            raise RuntimeError('observation failed')

        original = LookupError('original caller failure')
        with mock.patch.object(shared.subprocess, 'Popen', return_value=process) as spawn:
            with self.assertRaises(LookupError) as caught:
                with shared.service(self.fixture / 'service', self.fixture / 'token', after_stop=observer):
                    raise original
        self.assertIs(caught.exception, original)
        self.assertEqual(events, [('wait', {'timeout': 5}), ('observer', 'SharedDdc.py')])
        self.assertTrue(process.stdout.closed and process.stderr.closed)
        self.assertEqual(spawn.call_args.kwargs, dict(stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True))

    def test_readiness_failure_preserves_original_stderr_and_skips_observer(self):
        process = mock.Mock(returncode=3)
        process.poll.return_value = 3
        process.stdout = io.StringIO('')
        process.stderr = io.StringIO('original startup failure')
        observer = mock.Mock()
        with mock.patch.object(shared.subprocess, 'Popen', return_value=process):
            with self.assertRaisesRegex(RuntimeError, 'original startup failure'):
                with shared.service(self.fixture / 'service', self.fixture / 'token', after_stop=observer):
                    self.fail('readiness did not reject')
        observer.assert_not_called()
        self.assertTrue(process.stderr.closed)

    def test_actual_exit_redaction_and_source(self):
        lease = 'f' * 32
        process = self.process(stderr=self.token + ' ' + lease)
        with mock.patch.dict(os.environ, GITHUB_SHA='a' * 40, GITHUB_RUN_ID='123',
                             GITHUB_RUN_ATTEMPT='1'):
            value = self.read(self.evidence.worker('worker-0', 0, process, AssertionError()))
        self.assertEqual((value['expected_exit'], value['actual_exit']), (0, 1))
        self.assertEqual(value['source_sha'], 'a' * 40)
        self.assertEqual(value['stderr']['text'], '<redacted-token> <redacted-lease>')
        self.assertFalse(value['original_acceptance_replaced'])

    def test_expected_exit_with_unexpected_result_preserves_late_failure(self):
        process = self.process(1, '{"state":"unavailable","status":503}', self.token + ' ' + 'f' * 32)
        with mock.patch.object(driver.subprocess, 'run', return_value=process):
            state = driver.worker('http://127.0.0.1:1', self.fixture / 'token',
                                  'failing-importer', expected_exit=1)
        with self.assertRaises(KeyError) as failure:
            assert state['attempt'] == 2 and state['error'] == 'execution_failed'
        value = self.read(self.evidence.fixture(failure.exception))
        self.assertEqual(value['exception_type'], 'KeyError')
        completed = value['last_completed_worker']
        self.assertEqual((completed['expected_exit'], completed['actual_exit']), (1, 1))
        self.assertEqual(json.loads(completed['stdout']['text']), state)
        self.assertEqual(completed['stderr']['text'], '<redacted-token> <redacted-lease>')
        self.assertFalse(value['original_acceptance_replaced'])

    def test_completed_observation_is_bounded_latest_and_not_written_on_success(self):
        self.evidence.completed_worker('first', 0, self.process(0, 'old'))
        self.evidence.completed_worker('latest', 1, self.process(1, '漢' * MAX_STREAM, '\x00' * MAX_STREAM))
        self.assertFalse(self.evidence.directory.exists())
        value = self.read(self.evidence.fixture(KeyError('attempt')))
        completed = value['last_completed_worker']
        self.assertEqual(completed['worker_id'], 'latest')
        self.assertTrue(completed['stdout']['truncated'])
        self.assertTrue(completed['stderr']['truncated'])

    def test_missing_token_at_late_failure_omits_cached_completed_observation(self):
        self.evidence.completed_worker('last', 1, self.process(1, 'private-status', 'private-error'))
        (self.fixture / 'token').unlink()
        value = self.read(self.evidence.fixture(KeyError('attempt')))
        self.assertFalse(value['last_completed_worker']['available'])
        self.assertNotIn('private-status', json.dumps(value))
        self.assertNotIn('private-error', json.dumps(value))

    def test_utf8_and_credential_truncation_boundaries(self):
        for text in ('漢' * MAX_STREAM, '\x00' * MAX_STREAM, 'x' * (MAX_STREAM - 20) + self.token,
                     (self.token + ' ') * 900 + 'x' * 7960 + self.token + 'z' * MAX_STREAM):
            stream = self.evidence._stream(text, self.token)
            self.assertLessEqual(len(stream['text'].encode()), MAX_STREAM)
            self.assertNotIn(self.token, stream['text'])
        # Many early replacements shorten output: the observation prefix must not leak
        # the start of a token cut at its own boundary.
        prefix = (self.token + ' ') * 900
        text = prefix + 'x' * (MAX_STREAM + 512 - len(prefix) - 20) + self.token + 'tail'
        self.assertNotIn(self.token[:20], self.evidence._stream(text, self.token)['text'])
        value = self.read(self.evidence.worker('worker', 0,
                          self.process(stdout='\x00' * MAX_STREAM, stderr='漢' * MAX_STREAM), ValueError()))
        self.assertTrue(value['stdout']['truncated'])

    def test_missing_corrupt_or_symlink_token_omits_streams(self):
        token = self.fixture / 'token'
        for content in ('bad', ''):
            token.write_text(content)
            value = self.read(self.evidence.worker('worker', 0, self.process(stderr='private'), ValueError()))
            self.assertFalse(value['stderr']['available'])
            self.assertNotIn('private', json.dumps(value))
        token.unlink()
        try:
            token.symlink_to(self.root / 'foreign-token')
        except OSError:
            pass  # Unprivileged Windows may forbid creation; missing-token guard still runs.
        self.assertIsNone(self.evidence._token())

    def test_queue_snapshot_is_bounded_public_and_read_only(self):
        database = self.fixture / 'service/artifacts.sqlite3'
        database.parent.mkdir()
        with closing(sqlite3.connect(database)) as db, db:
            db.execute('CREATE TABLE jobs(id,state,attempt,worker,deadline,address,error,request,lease)')
            db.executemany('INSERT INTO jobs VALUES(?,?,?,?,?,?,?,?,?)',
                           [(str(i), 'running', 1, self.token, 3.0, None, 'f' * 32,
                             'private-payload', 'private-lease') for i in range(MAX_ROWS + 2)])
        before = database.read_bytes()
        value = self.read(self.evidence.fixture(AssertionError()))
        self.assertEqual(database.read_bytes(), before)
        queue = value['queue_snapshots'][0]
        self.assertTrue(queue['truncated'])
        self.assertEqual(len(queue['rows']), MAX_ROWS)
        self.assertEqual(set(queue['rows'][0]), {'id', 'state', 'attempt', 'worker',
                                              'deadline', 'address', 'error'})
        self.assertNotIn('private-', json.dumps(value))
        self.assertEqual(queue['rows'][0]['worker'], '<redacted-token>')
        self.assertEqual({p.suffix for p in self.evidence.directory.iterdir()}, {'.json'})
        database.unlink()  # Windows requires both writer and read-only observer handles closed.

    def test_foreign_database_symlink_rejected(self):
        foreign = self.root / 'foreign.sqlite3'
        foreign.write_bytes(b'private')
        path = self.fixture / 'service/artifacts.sqlite3'
        path.parent.mkdir()
        try:
            path.symlink_to(foreign)
        except OSError:
            self.skipTest('OS denied creating the symlink fixture')
        value = self.read(self.evidence.fixture(ValueError()))
        self.assertEqual(value['queue_snapshots'][0]['snapshot_error_type'], 'ValueError')

    def test_observer_errors_never_mask_original(self):
        original = AssertionError('primary failure')
        with mock.patch.object(driver.subprocess, 'run', side_effect=original) as run:
            with mock.patch.object(self.evidence, 'worker', side_effect=OSError('retention failed')):
                with self.assertRaises(AssertionError) as raised:
                    driver.worker('http://127.0.0.1:1', self.fixture / 'token', 'worker')
        self.assertIs(raised.exception, original)
        run.assert_called_once()

    def test_timeout_keeps_original_deadline_and_single_invocation(self):
        original = subprocess.TimeoutExpired(['worker'], 15, output=b'partial', stderr=self.token.encode())
        with mock.patch.object(driver.subprocess, 'run', side_effect=original) as run:
            with self.assertRaises(subprocess.TimeoutExpired) as raised:
                driver.worker('http://127.0.0.1:1', self.fixture / 'token', 'worker')
        self.assertIs(raised.exception, original)
        run.assert_called_once()
        self.assertEqual(run.call_args.kwargs, dict(capture_output=True, text=True, timeout=15))
        value = self.read(next(self.evidence.directory.glob('worker-*.json')))
        self.assertIsNone(value['actual_exit'])
        self.assertEqual(value['stdout']['text'], 'partial')

    def test_success_has_no_diagnostic_side_effects_and_exit_oracle_unchanged(self):
        with mock.patch.object(driver.subprocess, 'run', return_value=self.process(0, '{"state":"complete"}')):
            self.assertEqual(driver.worker('http://127.0.0.1:1', self.fixture / 'token', 'worker'),
                             {'state': 'complete'})
        self.assertFalse(self.evidence.directory.exists())
        with mock.patch.object(driver.subprocess, 'run', return_value=self.process()):
            with self.assertRaisesRegex(AssertionError, '^unexpected independent worker exit$'):
                driver.worker('http://127.0.0.1:1', self.fixture / 'token', 'worker')

    def test_concurrent_records_survive_fixture_cleanup(self):
        with ThreadPoolExecutor(max_workers=2) as pool:
            paths = list(pool.map(lambda identity: self.evidence.worker(identity, 0,
                              self.process(stderr=identity), AssertionError()), ('first', 'second')))
        (self.fixture / 'token').unlink()
        self.fixture.rmdir()
        self.assertEqual(len(set(paths)), 2)
        values = [self.read(path) for path in paths]
        self.assertEqual({v['worker_id'] for v in values}, {'first', 'second'})
        for value in values:
            self.assertEqual(value['stderr']['text'], value['worker_id'])

    def test_main_retains_fixture_before_cleanup_and_restores_context(self):
        original = AssertionError('original fixture failure')
        roots = []
        def fake_unit(root):
            roots.append(root)
            (root / 'token').write_text(self.token)
            raise original
        with mock.patch.object(driver, 'unit', side_effect=fake_unit), \
             mock.patch.object(driver, 'processes') as processes, \
             mock.patch.dict(os.environ, NEXORA_TEST_DISTRIBUTED_FAILURE_ROOT=str(self.root / 'main-evidence')):
            with self.assertRaises(AssertionError) as raised:
                driver.main()
        self.assertIs(raised.exception, original)
        processes.assert_not_called()
        self.assertIs(driver._failure_evidence, self.evidence)
        self.assertFalse(roots[0].exists())
        value = self.read(next((self.root / 'main-evidence').glob('case-*/fixture-*.json')))
        self.assertEqual(value['snapshot_phase'], 'after normal service teardown')

    def test_output_io_and_stderr_errors_do_not_mask_exit_assertion(self):
        blocked = self.root / 'blocked'
        blocked.write_text('not a directory')
        driver._failure_evidence = FailureEvidence(self.fixture, output=blocked)
        with mock.patch.object(driver.subprocess, 'run', return_value=self.process()), \
             mock.patch.object(driver, 'print', side_effect=OSError('closed stderr'), create=True):
            with self.assertRaisesRegex(AssertionError, '^unexpected independent worker exit$'):
                driver.worker('http://127.0.0.1:1', self.fixture / 'token', 'worker')
        self.assertFalse(list(self.root.glob('*.tmp')))


if __name__ == '__main__':
    unittest.main()
