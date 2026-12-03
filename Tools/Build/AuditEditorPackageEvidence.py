"""Inspect an original completed Windows Editor artifact; never execute its contents."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import stat
import subprocess
import tempfile
import zipfile

from AuditEditorEvidence import api, require, safe_error, validate_identity

REPOSITORY = 'jimlee1972/Nexora'
MAX_ARCHIVE = 2 * 1024**3
MAX_EXPANDED = 6 * 1024**3
MAX_JSON = 8 * 1024**2
MAX_ENTRIES = 50000
CHUNK = 1024**2


def pairs_unique(pairs):
    value = {}
    for key, item in pairs:
        require(key not in value, 'duplicate JSON key')
        value[key] = item
    return value


def json_object(data):
    def invalid_constant(_):
        raise ValueError('non-finite JSON value')
    value = json.loads(data, object_pairs_hook=pairs_unique, parse_constant=invalid_constant)
    require(isinstance(value, dict), 'JSON object required')
    return value


def canonical(name, directory=False):
    require(isinstance(name, str) and name and '\\' not in name and '\0' not in name,
            'unsafe archive path')
    path = PurePosixPath(name)
    require(not path.is_absolute() and all(p not in ('.', '..') and ':' not in p
                                         for p in path.parts), 'unsafe archive path')
    require(name == '/'.join(path.parts) + ('/' if directory else ''),
            'noncanonical archive path')
    return name


def members(archive):
    infos = archive.infolist()
    require(len(infos) <= MAX_ENTRIES, 'too many archive entries')
    require(sum(i.file_size for i in infos) <= MAX_EXPANDED, 'expanded archive too large')
    result, seen = {}, set()
    for info in infos:
        require(info.orig_filename == info.filename, 'archive filename was normalized by ZIP reader')
        name = canonical(info.filename, info.is_dir())
        identity = name.rstrip('/').casefold()
        require(identity not in seen, 'duplicate archive member')
        seen.add(identity)
        mode = stat.S_IFMT(info.external_attr >> 16)
        require(mode in (0, stat.S_IFREG, stat.S_IFDIR), 'nonregular archive member')
        require(mode != stat.S_IFDIR or info.is_dir(), 'invalid archive directory')
        require(not info.flag_bits & 1, 'encrypted archive member')
        require(info.compress_type in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED),
                'unsupported archive compression')
        if not info.is_dir():
            result[name] = info
    return result


def read_small(archive, inventory, name, limit=None):
    if limit is None:
        limit = MAX_JSON
    require(name in inventory, 'required evidence member missing: ' + name)
    info = inventory[name]
    require(info.file_size <= limit, 'evidence member too large')
    with archive.open(info) as stream:
        data = stream.read(limit + 1)
    require(len(data) == info.file_size and len(data) <= limit, 'invalid evidence size')
    return data


def stream_digest(stream, limit, destination=None):
    digest, count = hashlib.sha256(), 0
    while data := stream.read(CHUNK):
        count += len(data)
        require(count <= limit, 'archive data too large')
        digest.update(data)
        if destination:
            destination.write(data)
    return digest.hexdigest(), count


def file_digest(path):
    with path.open('rb') as stream:
        return stream_digest(stream, MAX_ARCHIVE)[0]


def verify_identity(run, job, artifact, repository, source, run_id, job_id, artifact_id):
    require(repository == REPOSITORY and re.fullmatch('[0-9a-f]{40}', source),
            'exact authorized repository/source required')
    validate_identity(run, job, repository, source, run_id)
    require(job['id'] == job_id and artifact['id'] == artifact_id, 'foreign job/artifact')
    require(run['status'] == 'completed' and run['conclusion'] == job['conclusion'] == 'success',
            'original producer did not complete successfully')
    require(run['path'] == '.github/workflows/editor-windows-package.yml' and
            run['event'] == 'workflow_dispatch' and job['name'] == 'package',
            'unexpected original package workflow')
    require(run['run_attempt'] == job['run_attempt'], 'foreign producer attempt')
    original = artifact['workflow_run']
    require(original['id'] == run_id and original['head_sha'] == source and
            original['repository_id'] == original['head_repository_id'] == run['repository']['id'],
            'foreign artifact run/source/repository')
    require(artifact['name'] == 'NexoraEditor-Windows-x64-' + source and not artifact['expired'],
            'unexpected or expired package artifact')
    require(type(artifact['size_in_bytes']) is int and 0 < artifact['size_in_bytes'] <= MAX_ARCHIVE,
            'artifact size outside audit bound')
    require(re.fullmatch('sha256:[0-9a-f]{64}', artifact['digest']), 'artifact digest required')


def verify_reload(receipt):
    require(receipt.get('status') == 'PASS' and type(receipt.get('cycles')) is int and
            receipt['cycles'] == 32 and receipt.get('full_32_cycle_gate') is True,
            'incomplete original 32-cycle receipt')
    for key in ('actual_ctrl_p', 'preserved_mtime_edits', 'stop_cancelled_real_compilation'):
        require(receipt.get(key) is True, 'missing original native reload observation')
    for key in ('exit', 'remaining_owned_job_processes'):
        require(type(receipt.get(key)) is int and receipt[key] == 0,
                'unclean original native reload teardown')
    require(isinstance(receipt.get('observed_children_terminated'), list) and
            receipt['observed_children_terminated'], 'missing owned compiler observation')
    require(all(isinstance(e, dict) and type(e.get('pid')) is int and e['pid'] > 0 and
                isinstance(e.get('name'), str) and e['name']
                for e in receipt['observed_children_terminated']), 'invalid owned compiler observation')
    sequence = receipt.get('sequence', [])
    require(isinstance(sequence, list) and len(sequence) == 33 and
            all(isinstance(e, dict) for e in sequence) and
            all(type(e.get('version')) is int for e in sequence) and
            [e['version'] for e in sequence] == list(range(33)), 'incomplete reload sequence')
    faults, recovery = receipt.get('faults', []), receipt.get('recovery', {})
    require(isinstance(faults, list) and len(faults) == 4 and
            all(isinstance(e, dict) for e in faults) and isinstance(recovery, dict) and
            [e.get('kind') for e in faults] == ['compile', 'restore', 'initialize', 'start'],
            'incomplete rejected-candidate sequence')
    generation = receipt.get('active_generation_before_faults')
    require(type(generation) is int and generation > 0, 'invalid original module generation')
    require(all(e.get('rejected') is True and e.get('old_dispatch_continued') is True and
                isinstance(e.get('diagnostic'), str) and e['diagnostic'] and
                type(e.get('generation')) is int and e['generation'] == generation for e in faults),
            'rejected candidates did not retain the active module')
    require(recovery.get('committed') is True and type(recovery.get('version')) is int and
            recovery['version'] == 40, 'missing valid original recovery')
    continuity = sequence + faults + [recovery]
    require(all(type(e.get(k)) is int and e[k] >= (0 if k == 'counter' else 1)
                for e in continuity for k in ('counter', 'scene', 'entity')),
            'invalid original state/handle observation')
    require(len({(e['scene'], e['entity']) for e in continuity}) == 1 and
            all(b['counter'] > a['counter'] for a, b in zip(continuity, continuity[1:])),
            'original state or handles did not survive')


def inspect_archive(path, source, temporary):
    with zipfile.ZipFile(path) as outer:
        inventory = members(outer)
        basename = 'NexoraEditor-Windows-x64-' + source[:12] + '.zip'
        names = [name for name in inventory if PurePosixPath(name).name == basename]
        require(len(names) == 1, 'one actual Editor ZIP required')
        name = names[0]
        prefix = name.removesuffix(basename)
        sidecar = read_small(outer, inventory, name + '.sha256', 4096).decode('ascii')
        require(re.fullmatch('[0-9a-f]{64}  ' + re.escape(basename) + '\r?\n', sidecar),
                'invalid Editor ZIP sidecar')
        info = inventory[name]
        require(info.file_size <= MAX_ARCHIVE, 'inner Editor ZIP too large')
        inner_size = info.file_size
        inner_path = temporary / 'editor.zip'
        with outer.open(info) as stream, inner_path.open('wb') as target:
            digest, count = stream_digest(stream, MAX_ARCHIVE, target)
        require(count == info.file_size and digest == sidecar[:64], 'Editor ZIP digest mismatch')
        receipts, hashes = {}, {}
        for relative in ('verification/result.json', 'verification/extracted/result.json',
                         'verification/extracted/game-build.json',
                         'verification/extracted/script-reload/receipt.json'):
            data = read_small(outer, inventory, prefix + relative)
            receipts[relative] = json_object(data)
            hashes[relative] = hashlib.sha256(data).hexdigest()
        staged = receipts['verification/result.json']
        extracted = receipts['verification/extracted/result.json']
        for receipt in (staged, extracted):
            require(receipt.get('status') == 'PASS' and receipt.get('console_attached') is False and
                    all(receipt.get(k) is True for k in
                        ('game_build', 'no_argument_startup', 'no_argument_game')),
                    'incomplete original relocated native process receipt')
        require(extracted.get('extracted_editor_play') is True and
                receipts['verification/extracted/game-build.json'].get('status') == 'PASS',
                'incomplete original extracted Build/Play receipt')
        verify_reload(receipts['verification/extracted/script-reload/receipt.json'])
    with zipfile.ZipFile(inner_path) as inner:
        files = members(inner)
        roots = {PurePosixPath(name).parts[0] for name in files}
        require(len(roots) == 1, 'one packaged Editor root required')
        package_root = next(iter(roots)) + '/'
        build = json_object(read_small(inner, files, package_root + 'build-info.json'))
        require(build.get('source_commit') == source and build.get('configuration') == 'Development'
                and build.get('architecture') == 'x64' and build.get('backend') == 'DX12'
                and isinstance(build.get('game_build_tools'), dict) and build['game_build_tools']
                and build.get('build_testing') is True,
                'foreign or incomplete packaged build identity')
        declared_bytes = read_small(inner, files, package_root + 'inventory.json')
        declared = json_object(declared_bytes)
        actual = {}
        for name, info in files.items():
            relative = name.removeprefix(package_root)
            canonical(relative)
            if relative == 'inventory.json':
                continue
            with inner.open(info) as stream:
                actual[relative], count = stream_digest(stream, MAX_EXPANDED)
            require(count == info.file_size, 'invalid packaged file size')
        require(declared == actual, 'packaged inventory hash mismatch')
        require(sorted(n for n in actual if '/' not in n and n.lower().endswith('.exe')) ==
                ['NexoraEditor.exe'], 'unexpected public executable')
        forbidden = {'nexoratwodplayer.exe', 'nexoratwodstudio.exe', 'nexoratwodassetcompiler.exe'}
        require(not any(PurePosixPath(n).name.lower() in forbidden for n in actual),
                'unexpected extra 2D application')
        require({'Runtime/GameRuntime.profile', 'Tools/cmake/bin/cmake.exe', 'Tools/ninja.exe',
                 'Tools/zig/zig.exe'} <= actual.keys(), 'incomplete private game-build installation')
    return dict(editor_zip_name=basename, editor_zip_bytes=inner_size,
                editor_zip_sha256=digest, sidecar=sidecar, build_info=build,
                inventory_sha256=hashlib.sha256(declared_bytes).hexdigest(),
                inventory_files=len(actual), receipt_sha256=hashes, receipts=receipts)


def download_artifact(repository, artifact_id, path):
    command = ['gh', 'api', f'repos/{repository}/actions/artifacts/{artifact_id}/zip']
    errors = []
    for raw in (False, True):
        with path.open('wb') as stream:
            result = subprocess.run(command + (['--allow-escape-sequences'] if raw else []),
                                    stdout=stream, stderr=subprocess.PIPE, timeout=300, check=False)
        if not result.returncode:
            return errors
        errors.append(dict(method='artifact-api-raw' if raw else 'artifact-api',
                           exit=result.returncode, error=safe_error(result.stderr)))
        if raw or b'the response contains terminal escape sequences; pass --allow-escape-sequences' not in result.stderr:
            break
    raise ValueError('artifact download failed: ' + json.dumps(errors))


def audit(repository, run_id, source, job_id, artifact_id, output):
    require(repository == REPOSITORY and re.fullmatch('[0-9a-f]{40}', source),
            'exact authorized repository/source required')
    require(all(type(i) is int and i > 0 for i in (run_id, job_id, artifact_id)),
            'one positive original run/job/artifact ID required')
    output.mkdir(parents=True, exist_ok=True)
    run = api(repository, f'actions/runs/{run_id}')
    job = api(repository, f'actions/jobs/{job_id}')
    artifact = api(repository, f'actions/artifacts/{artifact_id}')
    identity = dict(original_run_id=run_id, original_source_sha=source, original_job_id=job_id,
                    original_artifact_id=artifact_id, original_run_conclusion=run['conclusion'],
                    original_job_conclusion=job['conclusion'],
                    original_attempt=run['run_attempt'])
    (output / 'producer.json').write_text(json.dumps(identity, indent=2) + '\n')
    verify_identity(run, job, artifact, repository, source, run_id, job_id, artifact_id)
    with tempfile.TemporaryDirectory(prefix='nexora-package-read-only-') as temporary:
        temporary = Path(temporary)
        archive = temporary / 'artifact.zip'
        errors = download_artifact(repository, artifact_id, archive)
        require(archive.stat().st_size == artifact['size_in_bytes'], 'artifact byte count mismatch')
        require(file_digest(archive) == artifact['digest'][7:], 'artifact digest mismatch')
        report = inspect_archive(archive, source, temporary)
    summary = dict(audit_only=True, native_tests_executed=False, rendered_images_inspected=False,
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
    parser.add_argument('--run-id', type=int, default=os.environ.get('AUDIT_RUN_ID'))
    parser.add_argument('--source', default=os.environ.get('AUDIT_SOURCE_SHA', ''))
    parser.add_argument('--job-id', default=os.environ.get('AUDIT_JOB_IDS', ''))
    parser.add_argument('--artifact-id', type=int, default=os.environ.get('AUDIT_ARTIFACT_ID'))
    parser.add_argument('--output', type=Path, default=Path('artifacts/editor-evidence-audit/package'))
    args = parser.parse_args()
    try:
        require(re.fullmatch('[0-9]+', args.job_id), 'one original package job ID required')
        audit(os.environ.get('GITHUB_REPOSITORY', ''), args.run_id, args.source,
              int(args.job_id), args.artifact_id, args.output)
    except Exception as error:
        args.output.mkdir(parents=True, exist_ok=True)
        failure = dict(audit_only=True, native_tests_executed=False,
                       collector_error=safe_error(str(error).encode()))
        text = json.dumps(failure)
        (args.output / 'collector-error.json').write_text(text + '\n')
        print(text)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
