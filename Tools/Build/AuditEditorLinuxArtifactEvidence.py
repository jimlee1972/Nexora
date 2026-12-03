"""Read original Linux workflow receipts and hashes; never execute archive contents."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import tempfile
import zipfile

from AuditEditorEvidence import api, require, safe_error, validate_identity
from AuditEditorPackageEvidence import (MAX_ARCHIVE, download_artifact, file_digest,
                                       json_object, members, read_small, stream_digest)

REPOSITORY = 'jimlee1972/Nexora'
ROLES = {'editor-linux-validation-logs': 'Editor Linux display acceptance (Xvfb)',
         'showcase-linux-development-package-evidence': 'desktop (ubuntu-latest, linux-development)'}
SCOPES = {'source-services', 'source-reload', 'source-reimport', 'source-interleaved'}
SCOPE_ROOT = 'artifacts/editor-native-source-process-scope/'
INTERLEAVED_ROOT = 'artifacts/editor-packaged-source-interleaved/'
MAX_CAPTURE = 64 * 1024**2
MAX_CAPTURES = 128


def verify_identity(run, job, artifact, source, run_id, job_id, artifact_id):
    require(re.fullmatch('[0-9a-f]{40}', source), 'exact original source required')
    validate_identity(run, job, REPOSITORY, source, run_id)
    require(run['status'] == 'completed' and run['conclusion'] == job['conclusion'] == 'success',
            'original producer did not complete successfully')
    require(run['path'] == '.github/workflows/build.yml' and run['event'] == 'workflow_dispatch'
            and job['id'] == job_id and job['run_attempt'] == run['run_attempt'],
            'unexpected original workflow/job/attempt')
    require(artifact['id'] == artifact_id and artifact['name'] in ROLES and
            ROLES[artifact['name']] == job['name'] and not artifact['expired'],
            'foreign or expired workflow artifact')
    original = artifact['workflow_run']
    require(original['id'] == run_id and original['head_sha'] == source and
            original['repository_id'] == original['head_repository_id'] == run['repository']['id'],
            'foreign artifact source/run/repository')
    require(type(artifact['size_in_bytes']) is int and 0 < artifact['size_in_bytes'] <= MAX_ARCHIVE
            and re.fullmatch('sha256:[0-9a-f]{64}', artifact['digest']), 'invalid artifact size/digest')


def verify_scope(value):
    require({'name', 'original_exit', 'exit_code', 'interrupted', 'error',
             'leftover_descendants', 'cleanup_survivors', 'ownership'} <= value.keys(),
            'partial original process receipt')
    require(value.get('name') in SCOPES, 'unexpected original process scope')
    require(all(type(value.get(k)) is int and value[k] == 0
                for k in ('original_exit', 'exit_code')), 'failed original native process')
    require(value.get('interrupted') is None and value.get('error') is None and
            value.get('leftover_descendants') == [] and value.get('cleanup_survivors') == [],
            'incomplete or unclean original process scope')
    require(value.get('ownership') ==
            'Linux subreaper descendants; PID/starttime/UID checked per signal',
            'missing original process ownership contract')


def verify_interleaved(value):
    require(value.get('scope') == 'configured Editor SDK source/animation/pool adoption' and
            value.get('readonly') is False, 'unexpected original interleaved source scope')
    require(all(value.get(k) is True for k in ('passed', 'sdk_compiled_from_saved_settings',
            'authoring_unchanged', 'half_frame_clock_preserved', 'corrupt_and_missing_retained')),
            'incomplete original interleaved receipt')
    record = value.get('interleaved', {})
    require(isinstance(record, dict), 'original interleaved object required')
    require(type(record.get('successful_replacements')) is int and
            record['successful_replacements'] == 5 and
            type(record.get('reimport_publications')) is int and record['reimport_publications'] == 13,
            'incomplete original replacement/publication sequence')
    require(type(value.get('reimport_publications')) is int and value['reimport_publications'] == 13,
            'inconsistent original shared publication count')
    require(all(record.get(k) is True for k in ('identities_unchanged',
            'independent_source_pool_and_3d_pixels', 'old_module_continued')),
            'missing original continuity observations')
    require(record.get('failed_imports') == ['corrupt Atlas', 'missing Sprite source'],
            'missing original failed-import observations')
    require(value.get('rejected_reloads') ==
            [dict(code=5, fault='hidden pool during source reimport')],
            'missing original hidden-pool rejection')
    finalizers = record.get('retired_library_finalizers', [])
    require(isinstance(finalizers, list) and all(isinstance(e, list) and len(e) == 4 and
            all(isinstance(v, str) and re.fullmatch('-?[0-9]+', v) for v in e) for e in finalizers)
            and set(map(str, range(6))) <= {e[0] for e in finalizers},
            'missing original retired-library finalizers')
    cycles = record.get('cycles', [])
    require(isinstance(cycles, list) and len(cycles) == 4 and
            all(isinstance(e, dict) and type(e.get('code')) is int for e in cycles) and
            [e['code'] for e in cycles] == [1, 2, 3, 4], 'incomplete original interleaved cycles')
    for e in cycles:
        require(all(type(e.get(k)) is int and e[k] >= 0 for k in
                    ('old_ticks_before', 'old_ticks_after', 'source_publications')) and
                e['old_ticks_after'] > e['old_ticks_before'] and
                e['source_publications'] == 2 * e['code'] and
                isinstance(e.get('mask_sha256'), str) and
                re.fullmatch('[0-9a-f]{64}', e['mask_sha256']), 'invalid original cycle observation')
    live = value.get('reloads', [])
    require(isinstance(live, list) and len(live) == 6 and
            all(isinstance(e, dict) and type(e.get('code')) is int for e in live) and
            [e['code'] for e in live] == [0, 1, 2, 3, 4, 6], 'missing original recovery dispatch')
    for accepted, e in enumerate(live):
        require(type(e.get('accepted')) is int and e['accepted'] == accepted and
                type(e.get('runtime_generation')) is int and e['runtime_generation'] == accepted + 1
                and type(e.get('ticks')) is int and e['ticks'] > 0,
                'invalid original published generation/counter')
        require(all(isinstance(e.get(k), str) and re.fullmatch(pattern, e[k]) for k, pattern in
                    (('scene', '[0-9]+'), ('ids', '[0-9]+,[0-9]+'), ('pool', '[0-9]+:[0-9]+:[0-9]+'))),
                'missing original live handles')
    require(len({(e['scene'], e['ids'], e['pool']) for e in live}) == 1 and
            all(b['ticks'] > a['ticks'] for a, b in zip(live, live[1:])),
            'original handles/counters did not survive')


def inspect_archive(path):
    with zipfile.ZipFile(path) as archive:
        files = members(archive)
        scopes, hashes = {}, {}
        names = [n for n in files if n.startswith(SCOPE_ROOT)]
        require(len(names) == 4, 'exactly four original source-process receipts required')
        for name in sorted(names):
            basename = name.removeprefix(SCOPE_ROOT)
            match = re.fullmatch(r'([a-z-]+)-[0-9]+-[0-9]+\.json', basename)
            require(match is not None, 'unexpected process receipt member')
            data = read_small(archive, files, name)
            value = json_object(data)
            verify_scope(value)
            require(match[1] == value['name'] and value['name'] not in scopes,
                    'duplicate or mismatched original process receipt')
            scopes[value['name']] = value
            hashes[name] = hashlib.sha256(data).hexdigest()
        require(set(scopes) == SCOPES, 'incomplete original source-process inventory')
        receipts = [n for n in files if re.fullmatch(
            re.escape(INTERLEAVED_ROOT) + r'source-services-[0-9]+/receipt\.json', n)]
        require(len(receipts) == 1, 'one original timestamped interleaved receipt required')
        name = receipts[0]
        data = read_small(archive, files, name)
        value = json_object(data)
        verify_interleaved(value)
        hashes[name] = hashlib.sha256(data).hexdigest()
        captures = value.get('captures', [])
        require(isinstance(captures, list) and 0 < len(captures) <= MAX_CAPTURES,
                'bounded original capture inventory required')
        inspected = {}
        for entry in captures:
            require(isinstance(entry, dict), 'invalid capture inventory entry')
            filename, expected = entry.get('file'), entry.get('sha256')
            require(isinstance(filename, str) and re.fullmatch(r'[A-Za-z0-9_.-]+\.png', filename)
                    and filename not in inspected and isinstance(expected, str) and
                    re.fullmatch('[0-9a-f]{64}', expected), 'unsafe or duplicate capture identity')
            target = str(PurePosixPath(name).parent / filename)
            require(target in files and files[target].file_size <= MAX_CAPTURE,
                    'missing or oversized original capture')
            with archive.open(files[target]) as stream:
                digest, count = stream_digest(stream, MAX_CAPTURE)
            require(count == files[target].file_size and digest == expected,
                    'original capture hash mismatch')
            inspected[filename] = digest
        require({'interleaved-1.png', 'interleaved-2.png', 'interleaved-3.png',
                 'interleaved-4.png', 'interleaved-recovered.png'} <= inspected.keys(),
                'incomplete original interleaved captures')
    return dict(process_scopes=scopes, receipt_sha256=hashes, interleaved_receipt=value,
                capture_sha256=inspected, capture_bytes_hashed=True, rendered_images_inspected=False)


def audit(source, run_id, job_id, artifact_id, output, full_source_workflows=False):
    require(os.environ.get('GITHUB_REPOSITORY') == REPOSITORY and
            re.fullmatch('[0-9a-f]{40}', source), 'authorized repository/exact source required')
    require(all(type(i) is int and i > 0 for i in (run_id, job_id, artifact_id)),
            'positive original run/job/artifact IDs required')
    output.mkdir(parents=True, exist_ok=True)
    run = api(REPOSITORY, f'actions/runs/{run_id}')
    job = api(REPOSITORY, f'actions/jobs/{job_id}')
    artifact = api(REPOSITORY, f'actions/artifacts/{artifact_id}')
    identity = dict(original_run_id=run_id, original_source_sha=source, original_job_id=job_id,
                    original_artifact_id=artifact_id, original_attempt=run['run_attempt'],
                    original_run_conclusion=run['conclusion'], original_job_conclusion=job['conclusion'])
    (output / 'producer.json').write_text(json.dumps(identity, indent=2) + '\n')
    verify_identity(run, job, artifact, source, run_id, job_id, artifact_id)
    with tempfile.TemporaryDirectory(prefix='nexora-linux-evidence-read-only-') as temporary:
        archive = Path(temporary) / 'artifact.zip'
        errors = download_artifact(REPOSITORY, artifact_id, archive)
        require(archive.stat().st_size == artifact['size_in_bytes'] and
                file_digest(archive) == artifact['digest'][7:], 'original artifact size/digest mismatch')
        report = inspect_archive(archive)
        if full_source_workflows:
            from AuditEditorSourceWorkflowEvidence import inspect_source_workflows
            report.update(inspect_source_workflows(archive))
    summary = dict(audit_only=True, native_tests_executed=False,
                   archive_bytes_inspected_in_collector=True,
                   collector_source_sha=os.environ.get('GITHUB_SHA'),
                   artifact_sha256=artifact['digest'][7:], artifact_bytes=artifact['size_in_bytes'],
                   download_errors=errors, **identity, **report)
    text = json.dumps(summary, sort_keys=True)
    require(len(text.encode()) <= 512 * 1024, 'text evidence report too large')
    token = os.environ.get('GH_TOKEN')
    if token:
        text = text.replace(token, '<token>')
    (output / 'summary.json').write_text(text + '\n')
    print(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', default=os.environ.get('AUDIT_SOURCE_SHA', ''))
    parser.add_argument('--run-id', type=int, default=os.environ.get('AUDIT_RUN_ID'))
    parser.add_argument('--job-id', default=os.environ.get('AUDIT_JOB_IDS', ''))
    parser.add_argument('--artifact-id', type=int, default=os.environ.get('AUDIT_ARTIFACT_ID'))
    parser.add_argument('--full-source-workflows', action='store_true',
                        default=os.environ.get('AUDIT_FULL_SOURCE_WORKFLOWS') == '1')
    parser.add_argument('--output', type=Path, default=Path('artifacts/editor-evidence-audit/linux-workflow'))
    args = parser.parse_args()
    try:
        require(re.fullmatch('[0-9]+', args.job_id), 'one original Linux job required')
        audit(args.source, args.run_id, int(args.job_id), args.artifact_id, args.output,
              full_source_workflows=args.full_source_workflows)
    except Exception as error:
        args.output.mkdir(parents=True, exist_ok=True)
        text = json.dumps(dict(audit_only=True, native_tests_executed=False,
                               collector_error=safe_error(str(error).encode())))
        (args.output / 'collector-error.json').write_text(text + '\n')
        print(text)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
