#!/usr/bin/env python3
"""Hosted real-process negative control; preserves the separate positive acceptance."""
import hashlib
import json
import os
from pathlib import Path
import secrets
import tempfile

from DistributedBuildFailureEvidence import FailureEvidence, MAX_REPORT, MAX_STREAM
import TestDistributedBuild as driver
from TestSharedDdc import service


def main():
    previous = driver._failure_evidence
    try:
        with tempfile.TemporaryDirectory(prefix='nexora-cook-retention-control-') as directory:
            root = Path(directory)
            server_token, wrong_token = secrets.token_hex(32), secrets.token_hex(32)
            server_file, worker_file = root / 'server-token', root / 'token'
            server_file.write_text(server_token)
            worker_file.write_text(wrong_token)
            server_file.chmod(0o600)
            worker_file.chmod(0o600)
            evidence = FailureEvidence(root, controlled=True)
            driver._failure_evidence = evidence
            failure = None
            with service(root / 'service', server_file, program='DistributedBuild.py', prefix=('serve',),
                         after_stop=evidence.stopped_service) as (url, _):
                try:
                    driver.worker(url, worker_file, 'expected-auth-refusal', expected_exit=0)
                except AssertionError as error:
                    assert str(error) == 'unexpected independent worker exit'
                    failure = error
            assert failure is not None, 'negative control did not reach the original exit assertion'
            driver._retain_evidence('fixture', failure)
        assert not root.exists(), 'fixture cleanup did not complete'
        reports = sorted(evidence.directory.glob('*.json'))
        assert len(reports) == 2, 'worker and post-teardown reports must both survive cleanup'
        values, hashes = [], []
        for path in reports:
            content = path.read_bytes()
            assert len(content) <= MAX_REPORT
            assert server_token.encode() not in content and wrong_token.encode() not in content
            value = json.loads(content)
            assert value['controlled_negative'] and not value['original_acceptance_replaced']
            assert value['source_sha'] == os.environ.get('GITHUB_SHA')
            assert value['run_id'] == os.environ.get('GITHUB_RUN_ID')
            assert value['run_attempt'] == os.environ.get('GITHUB_RUN_ATTEMPT')
            values.append(value)
            hashes.append(dict(name=path.name, sha256=hashlib.sha256(content).hexdigest(), bytes=len(content)))
        worker = next(value for value in values if value['stage'] == 'worker')
        assert worker['expected_exit'] == 0 and worker['actual_exit'] == 1
        assert worker['subprocess_timeout_seconds'] == 15
        assert json.loads(worker['stdout']['text']) == {'state': 'unavailable', 'status': 401}
        fixture = next(value for value in values if value['stage'] == 'fixture')
        assert fixture['snapshot_phase'] == 'after normal service teardown'
        assert fixture['queue_snapshots'] == [{'fixture': 'service', 'rows': [], 'truncated': False}]
        completed = fixture['last_completed_worker']
        assert completed['worker_id'] == worker['worker_id'] == 'expected-auth-refusal'
        assert completed['expected_exit'] == 0 and completed['actual_exit'] == 1
        assert completed['subprocess_timeout_seconds'] == 15
        assert completed['stdout'] == worker['stdout'] and completed['stderr'] == worker['stderr']
        stopped = fixture['last_stopped_service']
        assert stopped['program'] == 'DistributedBuild.py' and type(stopped['pid']) is int
        assert stopped['pid'] > 0 and type(stopped['actual_exit']) is int
        assert stopped['snapshot_phase'] == 'after original service stop'
        assert stopped['read_state'] in ('eof', 'bounded')
        assert stopped['stderr']['available'] is True and type(stopped['stderr']['truncated']) is bool
        assert len(stopped['stderr']['text'].encode('utf-8')) <= MAX_STREAM
        print(json.dumps(dict(scope='expected negative control; not a product failure or native engine acceptance',
                              actual_worker_exit=1, actual_http_status=401,
                              original_assertion_preserved=True, fixture_cleaned=True,
                              retained_reports=hashes), sort_keys=True))
    finally:
        driver._failure_evidence = previous


if __name__ == '__main__':
    main()
