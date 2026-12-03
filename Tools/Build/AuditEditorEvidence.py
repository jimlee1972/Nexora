"""Read original same-repository Actions logs; never execute native tests or change results."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess


CASES = {
    'editor.linux_packaged_source_reload', 'editor.linux_packaged_source_services',
    'editor.linux_packaged_source_reimport', 'editor.linux_packaged_source_interleaved',
    'editor.linux_twod_asset_editing', 'editor.linux_sprite_source_workflow',
    'editor.linux_sprite_source_editing', 'editor.linux_sprite_source_inspector',
    'editor.linux_display_failure_artifacts', 'editor.twod_asset_editing_ui',
    'editor.linux_twod_asset_controls', 'twod.cooked_product_native',
    'editor.sprite_source_feedback_ui',
}
STAMP = re.compile(r'^\d{4}-\d\d-\d\dT[^ ]+\s+')
ANSI = re.compile(r'\x1b\[[0-?]*[ -/]*[@-~]')
ROW = re.compile(r'^\s*(\d+)/(\d+) Test\s+#(\d+):\s+(\S+)\s+\.{2,}(.*)$')


def require(value, message):
    if not value:
        raise ValueError(message)


def validate_identity(run, job, repository, source, run_id):
    require(run['id'] == run_id and run['head_sha'] == source, 'foreign run/source')
    require(run['repository']['full_name'] == repository, 'foreign repository')
    require(job['run_id'] == run_id and job['head_sha'] == source, 'foreign job/source')
    require(job['status'] == 'completed', 'original job is not complete')


def parse_log(text):
    lines = []
    for line in text.splitlines():
        columns = line.split('\t', 2)
        if len(columns) == 3 and STAMP.match(columns[2]):
            line = columns[2]  # Standard gh run view job/step prefixes.
        lines.append(ANSI.sub('', STAMP.sub('', line)))
    events = []
    for index, line in enumerate(lines):
        row = ROW.match(line)
        if not row:
            continue
        position, total, identity = map(int, row.group(1, 2, 3))
        require(0 < position <= total and identity > 0, 'invalid CTest position')
        tail = row[5].strip()
        status = ('passed' if re.match(r'Passed\b', tail) else
                  'skipped' if 'Skipped' in tail else
                  'not_run' if 'Not Run' in tail else 'failed')
        seconds = re.search(r'([\d.]+)\s+sec\b', tail)
        events.append(dict(position=position, total=total, case_id=identity, name=row[4],
                           status=status, seconds=float(seconds[1]) if seconds else None,
                           log_line=index + 1))
    largest = max((e['total'] for e in events), default=0)
    registry = [e for e in events if e['total'] == largest]
    complete = bool(registry) and len(registry) == largest
    complete = complete and len({e['case_id'] for e in registry}) == largest
    complete = complete and {e['position'] for e in registry} == set(range(1, largest + 1))
    failures = [e for e in events if e['status'] in ('failed', 'not_run')]
    contexts = []
    for event in failures:
        index = event['log_line'] - 1
        context = lines[max(0, index - 35):index + 45]
        contexts.append(dict(name=event['name'], lines=[line[:600] for line in context],
                             long_lines_truncated=any(len(line) > 600 for line in context)))
    return dict(largest_registry=largest, largest_registry_complete=complete,
                largest_registry_counts={s:sum(e['status'] == s for e in registry)
                                         for s in ('passed', 'skipped', 'failed', 'not_run')},
                skipped=[e for e in events if e['status'] == 'skipped'],
                failed=failures, failure_contexts=contexts,
                workflow_cases=[e for e in events if e['name'] in CASES],
                process_scopes=[line for line in lines if 'Native process scope:' in line],
                events=events)


def api(repository, path):
    result = subprocess.run(['gh', 'api', f'repos/{repository}/{path}'],
                            capture_output=True, check=False, timeout=60)
    require(result.returncode == 0, 'GitHub metadata read failed')
    return json.loads(result.stdout)


def safe_error(data):
    text = data.decode('utf-8', errors='replace')
    token = os.environ.get('GH_TOKEN')
    if token:
        text = text.replace(token, '<token>')
    return re.sub(r'https?://\S+', '<url>', text)[:600]


def audit(repository, run_id, source, job_ids, output):
    require(repository == 'jimlee1972/Nexora', 'repository outside authorized scope')
    require(re.fullmatch('[0-9a-f]{40}', source), 'exact source SHA required')
    require(run_id > 0 and 0 < len(job_ids) <= 4 and all(j > 0 for j in job_ids),
            'one to four valid job IDs required')
    require(len(set(job_ids)) == len(job_ids), 'duplicate job IDs')
    output.mkdir(parents=True, exist_ok=True)
    run = api(repository, f'actions/runs/{run_id}')
    reports = []
    for job_id in job_ids:
        job = api(repository, f'actions/jobs/{job_id}')
        validate_identity(run, job, repository, source, run_id)
        part = output / f'job-{job_id}.log.part'
        with part.open('wb') as stream:
            download = subprocess.run(['gh', 'api',
                f'repos/{repository}/actions/jobs/{job_id}/logs'], stdout=stream,
                stderr=subprocess.PIPE, check=False, timeout=120)
        errors = []
        if download.returncode:
            errors.append(dict(method='job-log-api', exit=download.returncode,
                               error=safe_error(download.stderr)))
        if (download.returncode and
                b'the response contains terminal escape sequences; pass --allow-escape-sequences'
                in download.stderr):
            # Preserve original bytes in the owned file, never in terminal output.
            # Retry only the CLI's explicit opt-in rejection; older CLIs need no flag.
            with part.open('wb') as stream:
                download = subprocess.run(['gh', 'api',
                    f'repos/{repository}/actions/jobs/{job_id}/logs', '--allow-escape-sequences'],
                    stdout=stream, stderr=subprocess.PIPE, check=False, timeout=120)
            if download.returncode:
                errors.append(dict(method='job-log-api-raw-escapes', exit=download.returncode,
                                   error=safe_error(download.stderr)))
        if download.returncode:
            with part.open('wb') as stream:
                download = subprocess.run(['gh', 'run', 'view', str(run_id), '--repo',
                    repository, '--job', str(job_id), '--log'], stdout=stream,
                    stderr=subprocess.PIPE, check=False, timeout=120)
            if download.returncode:
                errors.append(dict(method='standard-run-log-client', exit=download.returncode,
                                   error=safe_error(download.stderr)))
        (output / f'job-{job_id}-download.json').write_text(json.dumps(errors, indent=2) + '\n')
        if download.returncode:
            print(json.dumps(dict(audit_only=True, native_tests_executed=False,
                                  original_job=job_id, download_errors=errors)))
        require(download.returncode == 0, f'original log download failed for job {job_id}')
        log = part.with_suffix('')
        part.rename(log)
        data = log.read_bytes()
        parsed = parse_log(data.decode('utf-8', errors='replace'))
        report = dict(job_id=job_id, name=job['name'], source_sha=source,
                      original_job_conclusion=job['conclusion'],
                      log_sha256=hashlib.sha256(data).hexdigest(), download_errors=errors, **parsed)
        (output / f'job-{job_id}.json').write_text(json.dumps(report, indent=2) + '\n')
        concise = {k:v for k,v in report.items() if k != 'events'}
        concise['failure_contexts'] = report['failure_contexts'][:2]
        concise['additional_failure_contexts_in_artifact'] = max(
            0, len(report['failure_contexts']) - len(concise['failure_contexts']))
        reports.append(concise)
    summary = dict(audit_only=True, native_tests_executed=False,
                   collector_source_sha=os.environ.get('GITHUB_SHA'),
                   original_run_id=run_id, original_source_sha=source,
                   original_run_conclusion=run['conclusion'], jobs=reports)
    (output / 'summary.json').write_text(json.dumps(summary, indent=2) + '\n')
    print(json.dumps(summary, sort_keys=True))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--run-id', type=int, default=os.environ.get('AUDIT_RUN_ID'))
    parser.add_argument('--source', default=os.environ.get('AUDIT_SOURCE_SHA', ''))
    parser.add_argument('--job-ids', default=os.environ.get('AUDIT_JOB_IDS', ''))
    parser.add_argument('--output', type=Path, default=Path('artifacts/editor-evidence-audit'))
    args = parser.parse_args()
    require(args.run_id and re.fullmatch(r'\d+(,\d+)*', args.job_ids), 'run/jobs required')
    audit(os.environ.get('GITHUB_REPOSITORY', ''), args.run_id, args.source,
          [int(j) for j in args.job_ids.split(',')], args.output)


if __name__ == '__main__':
    main()
