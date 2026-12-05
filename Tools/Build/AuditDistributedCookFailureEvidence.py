"""Read an original failed mimalloc job's bounded cook postmortems; never execute archive contents."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path, PurePosixPath
import re
import tempfile
import zipfile

from AuditEditorEvidence import api, require, validate_identity
from AuditEditorPackageEvidence import download_artifact, json_object, members, read_small

REPOSITORY = 'jimlee1972/Nexora'
MAX_ARCHIVE = 2 * 1024**2
MAX_REPORT = 256 * 1024
PLATFORMS = {'linux-development': 'linux', 'windows-development': 'win32',
             'macos-development': 'darwin'}
BASE = {'schema', 'scope', 'stage', 'exception_type', 'controlled_negative',
        'original_acceptance_replaced', 'source_sha', 'run_id', 'run_attempt',
        'python', 'platform', 'controller_pid', 'monotonic_ns'}
WORKER = {'worker_id', 'expected_exit', 'actual_exit', 'subprocess_timeout_seconds', 'stdout', 'stderr'}
FIXTURE = {'snapshot_phase', 'queue_snapshots', 'queue_snapshots_omitted_for_bound',
           'last_completed_worker', 'last_stopped_service'}
PUBLIC_ROW = {'id', 'state', 'attempt', 'worker', 'deadline', 'address', 'error'}


def verify_identity(run, job, artifact, source, run_id, job_id, artifact_id):
    validate_identity(run, job, REPOSITORY, source, run_id)
    require(run['path'] == '.github/workflows/build.yml' and run['event'] == 'workflow_dispatch'
            and run['status'] in ('in_progress', 'completed') and run['conclusion'] in (None, 'failure'),
            'unexpected original producer')
    require(job['id'] == job_id and job['status'] == 'completed' and job['conclusion'] == 'failure'
            and job['run_attempt'] == run['run_attempt'], 'a completed original failed job is required')
    roles = {f'mimalloc backend ({preset})': preset for preset in PLATFORMS}
    require(job['name'] in roles, 'unsupported original failure role')
    preset = roles[job['name']]
    require(artifact['id'] == artifact_id and not artifact['expired']
            and artifact['name'] == f'distributed-cook-mimalloc-{preset}-{run_id}-{run["run_attempt"]}',
            'foreign or expired diagnostic artifact')
    original = artifact['workflow_run']
    require(original['id'] == run_id and original['head_sha'] == source
            and original['repository_id'] == original['head_repository_id'] == run['repository']['id'],
            'foreign artifact repository/source/run')
    require(type(artifact['size_in_bytes']) is int and 0 < artifact['size_in_bytes'] <= MAX_ARCHIVE
            and re.fullmatch(r'sha256:[0-9a-f]{64}', artifact['digest']), 'invalid diagnostic size/digest')
    return PLATFORMS[preset]


def bounded_text(value, limit):
    require(isinstance(value, str) and len(value.encode('utf-8')) <= limit, 'unbounded diagnostic string')
    require(not re.search(r'\b[0-9a-fA-F]{32}\b', value), 'unredacted lease-shaped string')


def verify_report(value, source, run_id, attempt, platform):
    require(BASE <= value.keys() and not set(value) - BASE - WORKER - FIXTURE,
            'unknown or partial postmortem fields')
    require(type(value['schema']) is int and value['schema'] == 1
            and value['scope'] == 'distributed cook acceptance failure postmortem'
            and value['original_acceptance_replaced'] is False
            and type(value['controlled_negative']) is bool, 'unexpected postmortem contract')
    require(value['source_sha'] == source and value['run_id'] == str(run_id)
            and value['run_attempt'] == str(attempt) and value['platform'] == platform,
            'foreign postmortem source/run/attempt/platform')
    require(isinstance(value['python'], list) and len(value['python']) == 3
            and all(type(v) is int and 0 <= v < 100 for v in value['python'])
            and all(type(value[k]) is int and value[k] > 0 for k in ('controller_pid', 'monotonic_ns')),
            'invalid postmortem process identity')
    require(isinstance(value['exception_type'], str)
            and re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]{0,63}', value['exception_type']), 'invalid exception type')
    if value['stage'] == 'worker':
        require(WORKER <= value.keys() and not set(value) & FIXTURE, 'partial worker postmortem')
        bounded_text(value['worker_id'], 64)
        require(type(value['expected_exit']) is int and value['expected_exit'] in (0, 1)
                and (value['actual_exit'] is None or type(value['actual_exit']) is int)
                and type(value['subprocess_timeout_seconds']) is int
                and value['subprocess_timeout_seconds'] == 15, 'changed original worker expectation/deadline')
        for key in ('stdout', 'stderr'):
            stream = value[key]
            require(isinstance(stream, dict) and type(stream.get('available')) is bool, 'invalid stream envelope')
            if stream['available']:
                require(set(stream) == {'available', 'text', 'truncated'}
                        and type(stream['truncated']) is bool, 'unexpected stream fields')
                bounded_text(stream['text'], 64 * 1024)
            else:
                require(set(stream) == {'available', 'reason'}, 'unexpected omitted stream fields')
                bounded_text(stream['reason'], 256)
    else:
        require(value['stage'] == 'fixture' and not set(value) & WORKER
                and value.get('snapshot_phase') == 'after normal service teardown', 'invalid fixture stage')
        if 'last_stopped_service' in value:
            stopped = value['last_stopped_service']
            require(isinstance(stopped, dict), 'invalid stopped service observation')
            if stopped.get('available') is False:
                require(set(stopped) == {'available', 'reason'}, 'private omitted service fields')
                bounded_text(stopped['reason'], 256)
            else:
                require(set(stopped) == {'program', 'pid', 'actual_exit', 'snapshot_phase',
                                        'monotonic_ns', 'read_state', 'stderr'},
                        'partial or private stopped service fields')
                require(stopped['program'] == 'DistributedBuild.py'
                        and type(stopped['pid']) is int and 0 < stopped['pid'] < 2**32
                        and stopped['pid'] != value['controller_pid']
                        and type(stopped['actual_exit']) is int
                        and -2**31 <= stopped['actual_exit'] < 2**32
                        and type(stopped['monotonic_ns']) is int
                        and 0 < stopped['monotonic_ns'] <= value['monotonic_ns']
                        and stopped['snapshot_phase'] == 'after original service stop'
                        and stopped['read_state'] in ('eof', 'bounded', 'would-block'),
                        'invalid stopped service identity/phase')
                stream = stopped['stderr']
                require(isinstance(stream, dict) and type(stream.get('available')) is bool,
                        'invalid service stderr envelope')
                if stopped['read_state'] == 'would-block':
                    require(stream['available'] is False and set(stream) == {'available', 'reason'},
                            'would-block service stream must be omitted')
                    bounded_text(stream['reason'], 256)
                else:
                    require(stream['available'] is True
                            and set(stream) == {'available', 'text', 'truncated'}
                            and type(stream['truncated']) is bool
                            and (stopped['read_state'] != 'bounded' or stream['truncated']),
                            'invalid service stderr bound')
                    bounded_text(stream['text'], 64 * 1024)
        if 'last_completed_worker' in value:
            completed = value['last_completed_worker']
            require(isinstance(completed, dict), 'invalid completed-worker observation')
            if completed.get('available') is False:
                require(set(completed) == {'available', 'reason'}, 'unexpected omitted observation fields')
                bounded_text(completed['reason'], 256)
            else:
                require(set(completed) == WORKER, 'partial or private completed-worker observation')
                envelope = {k: value[k] for k in BASE}
                envelope.update(completed, stage='worker')
                verify_report(envelope, source, run_id, attempt, platform)
        if 'queue_snapshots' not in value:
            require(value.get('queue_snapshots_omitted_for_bound') is True, 'missing bounded fixture state')
            return
        queues = value['queue_snapshots']
        require(isinstance(queues, list) and len(queues) <= 5, 'unbounded queue snapshots')
        for queue in queues:
            require(isinstance(queue, dict), 'invalid queue record')
            if queue.get('available') is False:
                require(set(queue) == {'available', 'reason'}, 'unexpected omitted state')
                bounded_text(queue['reason'], 256)
                continue
            require(queue.get('fixture') in ('service', 'unit', 'quota', 'large', 'collision')
                    and not set(queue) - {'fixture', 'rows', 'truncated', 'snapshot_error_type'},
                    'foreign fixture or private queue fields')
            if 'snapshot_error_type' in queue:
                bounded_text(queue['snapshot_error_type'], 64)
                require('rows' not in queue, 'ambiguous queue snapshot')
                continue
            require(type(queue.get('truncated')) is bool and isinstance(queue.get('rows'), list)
                    and len(queue['rows']) <= 32, 'unbounded queue rows')
            for row in queue['rows']:
                require(isinstance(row, dict) and set(row) == PUBLIC_ROW, 'private or partial queue row')
                for item in row.values():
                    if isinstance(item, str):
                        bounded_text(item, 256)
                    else:
                        require(item is None or type(item) in (int, float), 'non-scalar queue field')
                        require(type(item) is not float or math.isfinite(item), 'non-finite queue field')


def inspect_archive(path, source, run_id, attempt, platform):
    require(path.stat().st_size <= MAX_ARCHIVE, 'oversized diagnostic ZIP')
    reports = []
    with zipfile.ZipFile(path) as archive:
        inventory = members(archive)
        require(0 < len(inventory) <= 8 and sum(i.file_size for i in inventory.values()) <= MAX_ARCHIVE,
                'unbounded diagnostic member inventory')
        for name, info in sorted(inventory.items()):
            require(re.fullmatch(r'(fixture|worker)-[0-9]+-[0-9]+\.json', PurePosixPath(name).name),
                    'non-postmortem archive member')
            require(info.file_size <= MAX_REPORT, 'oversized postmortem')
            data = read_small(archive, inventory, name, limit=MAX_REPORT)
            value = json_object(data)
            verify_report(value, source, run_id, attempt, platform)
            reports.append(dict(member=name, bytes=len(data), sha256=hashlib.sha256(data).hexdigest(), report=value))
    require(any(r['report']['stage'] == 'fixture' and r['report']['controlled_negative'] is False
                for r in reports), 'only controls or no original failed fixture retained')
    return reports


def audit(repository, run_id, source, job_id, artifact_id, output):
    require(repository == REPOSITORY and re.fullmatch(r'[0-9a-f]{40}', source), 'exact authorized source required')
    require(all(type(v) is int and v > 0 for v in (run_id, job_id, artifact_id)), 'positive identities required')
    run = api(repository, f'actions/runs/{run_id}')
    job = api(repository, f'actions/jobs/{job_id}')
    artifact = api(repository, f'actions/artifacts/{artifact_id}')
    platform = verify_identity(run, job, artifact, source, run_id, job_id, artifact_id)
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temporary:
        path = Path(temporary) / 'postmortems.zip'
        download_artifact(repository, artifact_id, path)
        require(path.stat().st_size == artifact['size_in_bytes']
                and 'sha256:' + hashlib.sha256(path.read_bytes()).hexdigest() == artifact['digest'],
                'original diagnostic ZIP size/digest mismatch')
        reports = inspect_archive(path, source, run_id, run['run_attempt'], platform)
    summary = dict(schema=1, audit_only=True, diagnostic_only=True, native_tests_executed=False,
                   collector_source_sha=os.environ.get('GITHUB_SHA'), original_source_sha=source,
                   original_run_id=run_id, original_job_id=job_id, original_artifact_id=artifact_id,
                   original_run_conclusion=run['conclusion'], original_job_conclusion=job['conclusion'],
                   original_attempt=run['run_attempt'], original_acceptance_passed=False,
                   original_acceptance_replaced=False, artifact_bytes=artifact['size_in_bytes'],
                   artifact_sha256=artifact['digest'][7:], archive_bytes_inspected_in_collector=True,
                   rendered_images_inspected=False, reports=reports)
    (output / 'distributed-cook-failure-summary.json').write_text(json.dumps(summary, indent=2) + '\n')
    print(json.dumps(summary, sort_keys=True))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--run-id', type=int, default=os.environ.get('AUDIT_RUN_ID'))
    parser.add_argument('--source', default=os.environ.get('AUDIT_SOURCE_SHA', ''))
    parser.add_argument('--job-ids', default=os.environ.get('AUDIT_JOB_IDS', ''))
    parser.add_argument('--artifact-id', type=int, default=os.environ.get('AUDIT_ARTIFACT_ID'))
    parser.add_argument('--output', type=Path, default=Path('artifacts/editor-evidence-audit'))
    args = parser.parse_args()
    require(re.fullmatch(r'[0-9]+', args.job_ids), 'exactly one failed producer job required')
    audit(os.environ.get('GITHUB_REPOSITORY'), args.run_id, args.source,
          int(args.job_ids), args.artifact_id, args.output)


if __name__ == '__main__':
    main()
