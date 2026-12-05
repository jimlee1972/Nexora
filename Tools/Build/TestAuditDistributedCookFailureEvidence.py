"""Pure ZIP/JSON and metadata refusal guards; no worker, service, SDK or native execution."""
import json
import importlib.util
import os
from pathlib import Path
import stat
import tempfile
import unittest
from unittest import mock
import zipfile

import AuditDistributedCookFailureEvidence as audit

SOURCE = 'a' * 40


def fixture():
    return dict(schema=1, scope='distributed cook acceptance failure postmortem', stage='fixture',
                exception_type='KeyError', controlled_negative=False, original_acceptance_replaced=False,
                source_sha=SOURCE, run_id='9', run_attempt='1', python=[3, 15, 2], platform='darwin',
                controller_pid=99, monotonic_ns=100, snapshot_phase='after normal service teardown',
                queue_snapshots=[dict(fixture='service', rows=[dict(id='b' * 64, state='queued',
                    attempt=1, worker='', deadline=0, address=None, error='execution_failed')], truncated=False)])


def worker():
    value = fixture()
    for key in ('queue_snapshots', 'snapshot_phase'):
        value.pop(key)
    value.update(stage='worker', controlled_negative=True, exception_type='AssertionError', worker_id='control',
                 expected_exit=0, actual_exit=1, subprocess_timeout_seconds=15,
                 stdout=dict(available=True, text='{"state":"unavailable","status":401}', truncated=False),
                 stderr=dict(available=True, text='', truncated=False))
    return value


def stopped_service():
    return dict(program='DistributedBuild.py', pid=123, actual_exit=-15,
                snapshot_phase='after original service stop', monotonic_ns=90,
                read_state='eof', stderr=dict(available=True, text='redacted server error', truncated=False))


class FailureInspectionTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name) / 'evidence.zip'

    def archive(self, values=None):
        values = values or {'case-1-99/fixture-99-100.json': fixture(),
                            'case-2-99/worker-99-101.json': worker()}
        with zipfile.ZipFile(self.path, 'w', compression=zipfile.ZIP_DEFLATED) as target:
            for name, value in values.items():
                target.writestr(name, value if isinstance(value, bytes) else json.dumps(value))
        return audit.inspect_archive(self.path, SOURCE, 9, 1, 'darwin')

    def test_actual_failure_and_control_remain_distinct(self):
        reports = self.archive()
        self.assertEqual(len(reports), 2)
        actual = next(r['report'] for r in reports if not r['report']['controlled_negative'])
        self.assertEqual(actual['exception_type'], 'KeyError')
        self.assertFalse(actual['original_acceptance_replaced'])

    def test_optional_stopped_service_is_bound_and_backward_compatible(self):
        value = fixture()
        audit.verify_report(value, SOURCE, 9, 1, 'darwin')
        value['last_stopped_service'] = stopped_service()
        audit.verify_report(value, SOURCE, 9, 1, 'darwin')
        value['last_stopped_service']['token_file'] = 'private'
        with self.assertRaises(ValueError):
            audit.verify_report(value, SOURCE, 9, 1, 'darwin')
        value['last_stopped_service'] = dict(available=False, reason='fixture token unavailable')
        audit.verify_report(value, SOURCE, 9, 1, 'darwin')

    def test_actual_producer_stopped_record_matches_reader_without_native_execution(self):
        path = Path(__file__).resolve().parents[1] / 'Production/DistributedBuildFailureEvidence.py'
        spec = importlib.util.spec_from_file_location('cook_service_evidence_contract', path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        root = self.path.parent / 'fixture'
        root.mkdir()
        token = root / 'token'
        token.write_text('0' * 64)
        evidence = module.FailureEvidence(root, output=self.path.parent / 'retained')
        process = mock.Mock(returncode=1, pid=os.getpid() + 100)
        process.stderr.fileno.return_value = 17
        with mock.patch.dict(os.environ, GITHUB_SHA=SOURCE, GITHUB_RUN_ID='9', GITHUB_RUN_ATTEMPT='1'), \
                mock.patch.object(module.os, 'set_blocking'), \
                mock.patch.object(module.os, 'read', side_effect=[b'0' * 64 + b' ' + b'f' * 32, b'']):
            evidence.stopped_service('DistributedBuild.py', token, process)
            value = json.loads(evidence.fixture(AssertionError()).read_text())
        audit.verify_report(value, SOURCE, 9, 1, value['platform'])
        self.assertEqual(value['last_stopped_service']['stderr']['text'],
                         '<redacted-token> <redacted-lease>')

    def test_stopped_service_identity_phase_and_live_pipe_claims_reject(self):
        for key, bad in [('program', 'Other.py'), ('pid', True), ('pid', 99), ('pid', 0),
                         ('actual_exit', False), ('snapshot_phase', 'before service stop'),
                         ('monotonic_ns', 101), ('read_state', 'live')]:
            value = fixture()
            value['last_stopped_service'] = dict(stopped_service(), **{key: bad})
            with self.subTest(key=key, bad=bad), self.assertRaises(ValueError):
                audit.verify_report(value, SOURCE, 9, 1, 'darwin')

    def test_stopped_service_stream_bounds_redaction_and_omission_refuse(self):
        for stream in [dict(available=True, text='f' * 32, truncated=False),
                       dict(available=True, text='x' * (64 * 1024 + 1), truncated=False),
                       dict(available=True, text='', truncated=0)]:
            value = fixture()
            value['last_stopped_service'] = dict(stopped_service(), stderr=stream)
            with self.subTest(stream_type=type(stream['truncated'])), self.assertRaises(ValueError):
                audit.verify_report(value, SOURCE, 9, 1, 'darwin')
        value = fixture()
        value['last_stopped_service'] = dict(stopped_service(), read_state='would-block')
        with self.assertRaises(ValueError):
            audit.verify_report(value, SOURCE, 9, 1, 'darwin')
        value['last_stopped_service']['stderr'] = dict(available=False, reason='would block')
        audit.verify_report(value, SOURCE, 9, 1, 'darwin')
        value['last_stopped_service']['read_state'] = 'bounded'
        value['last_stopped_service']['stderr'] = dict(available=True, text='bounded', truncated=False)
        with self.assertRaises(ValueError):
            audit.verify_report(value, SOURCE, 9, 1, 'darwin')

    def test_identity_requires_failed_original_role_and_bound_artifact(self):
        run = dict(id=9, head_sha=SOURCE, repository=dict(full_name=audit.REPOSITORY, id=7),
                   path='.github/workflows/build.yml', event='workflow_dispatch', status='in_progress',
                   conclusion=None, run_attempt=1)
        job = dict(id=11, run_id=9, head_sha=SOURCE, status='completed', conclusion='failure',
                   run_attempt=1, name='mimalloc backend (macos-development)')
        artifact = dict(id=13, expired=False, name='distributed-cook-mimalloc-macos-development-9-1',
                        size_in_bytes=1024, digest='sha256:' + 'c' * 64,
                        workflow_run=dict(id=9, head_sha=SOURCE, repository_id=7, head_repository_id=7))
        self.assertEqual(audit.verify_identity(run, job, artifact, SOURCE, 9, 11, 13), 'darwin')
        for key, value in [('conclusion', 'success'), ('head_sha', 'd' * 40), ('run_attempt', 2),
                           ('name', 'Editor Linux display acceptance (Xvfb)')]:
            changed = dict(job, **{key: value})
            with self.subTest(key=key), self.assertRaises(ValueError):
                audit.verify_identity(run, changed, artifact, SOURCE, 9, 11, 13)
        for key, value in [('digest', ''), ('expired', True), ('name', 'editor-linux-validation-logs'),
                           ('size_in_bytes', audit.MAX_ARCHIVE + 1)]:
            with self.subTest(key=key), self.assertRaises(ValueError):
                audit.verify_identity(run, job, dict(artifact, **{key: value}), SOURCE, 9, 11, 13)

    def test_report_source_attempt_platform_and_expectations_are_bound(self):
        for key, value in [('source_sha', 'd' * 40), ('run_id', '10'), ('run_attempt', '2'),
                           ('platform', 'win32'), ('original_acceptance_replaced', True),
                           ('subprocess_timeout_seconds', 16)]:
            bad = worker()
            bad[key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                audit.verify_report(bad, SOURCE, 9, 1, 'darwin')

    def test_control_only_cannot_stand_in_for_actual_failure(self):
        with self.assertRaises(ValueError):
            self.archive({'case-1-99/worker-99-100.json': worker()})

    def test_optional_completed_observation_is_bounded_and_backward_compatible(self):
        value = fixture()
        value['last_completed_worker'] = {key: worker()[key] for key in audit.WORKER}
        audit.verify_report(value, SOURCE, 9, 1, 'darwin')
        value['last_completed_worker']['payload_hex'] = 'private'
        with self.assertRaises(ValueError):
            audit.verify_report(value, SOURCE, 9, 1, 'darwin')
        value['last_completed_worker'] = dict(available=False, reason='fixture token unavailable')
        audit.verify_report(value, SOURCE, 9, 1, 'darwin')

    def test_traversal_symlink_and_nonreport_members_reject(self):
        for name in ('../fixture-99-100.json', '/fixture-99-100.json', 'case-1/token.json'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                self.archive({name: fixture()})
        with zipfile.ZipFile(self.path, 'w') as target:
            info = zipfile.ZipInfo('case-1-99/fixture-99-100.json')
            info.external_attr = (stat.S_IFLNK | 0o777) << 16
            target.writestr(info, 'target')
        with self.assertRaises(ValueError):
            audit.inspect_archive(self.path, SOURCE, 9, 1, 'darwin')

    def test_duplicate_json_private_fields_and_unredacted_lease_reject(self):
        with self.assertRaises(ValueError):
            self.archive({'case-1-99/fixture-99-100.json': b'{"schema":1,"schema":1}'})
        for modify in ('private', 'lease', 'nan'):
            bad = fixture()
            if modify == 'private':
                bad['queue_snapshots'][0]['rows'][0]['lease'] = '<redacted-lease>'
            elif modify == 'lease':
                bad['queue_snapshots'][0]['rows'][0]['worker'] = 'f' * 32
            else:
                bad['queue_snapshots'][0]['rows'][0]['deadline'] = float('nan')
            with self.subTest(modify=modify), self.assertRaises(ValueError):
                self.archive({'case-1-99/fixture-99-100.json': bad})

    def test_member_count_report_and_stream_bounds_reject(self):
        with self.assertRaises(ValueError):
            self.archive({f'case-1-99/fixture-99-{i}.json': fixture() for i in range(9)})
        with self.assertRaises(ValueError):
            self.archive({'case-1-99/fixture-99-100.json': b' ' * (audit.MAX_REPORT + 1)})
        bad = worker()
        bad['stdout']['text'] = 'x' * (64 * 1024 + 1)
        with self.assertRaises(ValueError):
            audit.verify_report(bad, SOURCE, 9, 1, 'darwin')

    def test_missing_token_and_bounded_snapshot_omission_remain_visible(self):
        value = fixture()
        value['queue_snapshots'] = [dict(available=False, reason='fixture token unavailable; state omitted')]
        audit.verify_report(value, SOURCE, 9, 1, 'darwin')
        value.pop('queue_snapshots')
        value['queue_snapshots_omitted_for_bound'] = True
        audit.verify_report(value, SOURCE, 9, 1, 'darwin')


if __name__ == '__main__':
    unittest.main()
