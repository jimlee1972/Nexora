"""Read bounded native compiler-close receipts from original successful hosted artifacts."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import tempfile
import zipfile

from AuditEditorEvidence import api, require, safe_error, validate_identity
from AuditEditorPackageEvidence import MAX_ARCHIVE, download_artifact, file_digest, json_object, members, read_small

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'Tests/EditorImGui'))
from NativeCompilerOwnership import verify_close_receipt

REPOSITORY = 'jimlee1972/Nexora'
RECEIPTS = 'artifacts/editor-native-compiler-close/'
SCOPES = 'artifacts/editor-native-compiler-close-process-scope/'
ROLES = {
    ('editor-linux-validation-logs', 'Editor Linux display acceptance (Xvfb)'): '.github/workflows/build.yml',
    ('showcase-linux-development-package-evidence', 'desktop (ubuntu-latest, linux-development)'): '.github/workflows/build.yml',
    ('editor-native-compiler-close-diagnostics', 'Linux SDK compiler close'): '.github/workflows/twod-native-diagnostics.yml',
}


def verify_identity(run, job, artifact, source, run_id, job_id, artifact_id):
    require(isinstance(source, str) and re.fullmatch('[0-9a-f]{40}', source), 'exact source required')
    validate_identity(run, job, REPOSITORY, source, run_id)
    require(run['status'] == job['status'] == 'completed' and run['conclusion'] == job['conclusion'] == 'success'
            and run['event'] == 'workflow_dispatch', 'successful original manual producer required')
    require(job['id'] == job_id and job['run_attempt'] == run['run_attempt'] and
            artifact['id'] == artifact_id and not artifact['expired'], 'foreign job/artifact/attempt')
    require(ROLES.get((artifact['name'], job['name'])) == run['path'], 'foreign producer role/workflow')
    link = artifact['workflow_run']
    require(link['id'] == run_id and link['head_sha'] == source and
            link['repository_id'] == link['head_repository_id'] == run['repository']['id'],
            'foreign artifact repository/run/source')
    require(type(artifact['size_in_bytes']) is int and 0 < artifact['size_in_bytes'] <= MAX_ARCHIVE
            and re.fullmatch('sha256:[0-9a-f]{64}', artifact['digest']), 'invalid artifact size/digest')


def inspect_archive(path):
    with zipfile.ZipFile(path) as archive:
        files = members(archive)
        receipts = [name for name in files if re.fullmatch(re.escape(RECEIPTS) +
                    r'compiler-close-[0-9]+/receipt\.json', name)]
        scopes = [name for name in files if name.startswith(SCOPES)]
        require(len(receipts) == len(scopes) == 1, 'one original close receipt/process scope required')
        require([name for name in files if name.startswith(RECEIPTS) and name.endswith('.json')] == receipts,
                'unexpected JSON in the native close receipt namespace')
        require(re.fullmatch(re.escape(SCOPES) + r'compiler-close-[0-9]+-[0-9]+\.json', scopes[0]),
                'unexpected native close process receipt path')
        payloads = {name:read_small(archive, files, name) for name in [*receipts, *scopes]}
        receipt, scope = [json_object(payloads[name]) for name in [*receipts, *scopes]]
        verify_close_receipt(receipt)
        require(scope.get('name') == 'compiler-close' and all(type(scope.get(k)) is int and
                scope[k] == 0 for k in ('original_exit','exit_code')), 'native close scope failed')
        require({'interrupted','error','leftover_descendants','cleanup_survivors','ownership'} <= scope.keys()
                and scope['interrupted'] is None and scope['error'] is None and
                scope['leftover_descendants'] == scope['cleanup_survivors'] == [] and
                scope['ownership'] == 'Linux subreaper descendants; PID/starttime/UID checked per signal',
                'native close required supervisor cleanup or incomplete ownership')
        # Commands/failure streams stay in their original archive; emit only the checked observations.
        allowed = ('schema','passed','scope','actions','cleanup_errors','editor_exit','exit_reason',
                   'compiler_live_after_editor_exit','initial_live','admissions_before_close',
                   'admissions_after_close','late_generation_dispatched','authored_before_edit',
                   'authored_expected','authored_after_close','compiler','close_requested_monotonic_ns',
                   'editor_exited_monotonic_ns')
        return dict(receipt_observations={key:receipt[key] for key in allowed}, process_scope=scope,
                    receipt_sha256={name:hashlib.sha256(data).hexdigest() for name,data in payloads.items()})


def audit(source, run_id, job_id, artifact_id, output):
    require(os.environ.get('GITHUB_REPOSITORY') == REPOSITORY and
            all(type(value) is int and value > 0 for value in (run_id,job_id,artifact_id)),
            'authorized repository and positive original IDs required')
    output.mkdir(parents=True, exist_ok=True)
    run, job, artifact = [api(REPOSITORY,path) for path in
                          (f'actions/runs/{run_id}',f'actions/jobs/{job_id}',f'actions/artifacts/{artifact_id}')]
    identity = dict(original_source_sha=source, original_run_id=run_id, original_job_id=job_id,
                    original_artifact_id=artifact_id, original_attempt=run['run_attempt'],
                    original_run_conclusion=run['conclusion'], original_job_conclusion=job['conclusion'])
    (output / 'producer.json').write_text(json.dumps(identity, indent=2)+'\n')
    verify_identity(run,job,artifact,source,run_id,job_id,artifact_id)
    with tempfile.TemporaryDirectory(prefix='nexora-compiler-close-read-only-') as temporary:
        path = Path(temporary)/'original.zip'
        errors = download_artifact(REPOSITORY,artifact_id,path)
        require(path.stat().st_size == artifact['size_in_bytes'] and
                file_digest(path) == artifact['digest'][7:], 'original artifact byte/digest mismatch')
        report = inspect_archive(path)
    summary = dict(audit_only=True, native_tests_executed=False, rendered_images_inspected=False,
                   archive_bytes_inspected_in_collector=True, collector_source_sha=os.environ.get('GITHUB_SHA'),
                   artifact_sha256=artifact['digest'][7:], artifact_bytes=artifact['size_in_bytes'],
                   download_errors=errors, **identity, **report)
    text = json.dumps(summary, sort_keys=True)
    require(len(text.encode()) <= 512*1024, 'text evidence report too large')
    token = os.environ.get('GH_TOKEN')
    if token:
        text = text.replace(token, '<token>')
    (output/'summary.json').write_text(text+'\n')
    print(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',type=Path,default=Path('artifacts/editor-evidence-audit/compiler-close'))
    args = parser.parse_args()
    try:
        ids = [os.environ.get(key,'') for key in ('AUDIT_RUN_ID','AUDIT_JOB_IDS','AUDIT_ARTIFACT_ID')]
        require(all(re.fullmatch('[0-9]+', value) for value in ids), 'one original run/job/artifact required')
        audit(os.environ.get('AUDIT_SOURCE_SHA',''),*map(int,ids),args.output)
    except Exception as error:
        args.output.mkdir(parents=True,exist_ok=True)
        text = json.dumps(dict(audit_only=True,native_tests_executed=False,collector_error=safe_error(str(error).encode())))
        (args.output/'collector-error.json').write_text(text+'\n')
        print(text)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
