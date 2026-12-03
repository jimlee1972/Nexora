"""Synthetic archive/receipt guards: no GitHub, native, build or packaging execution."""
import contextlib
import copy
import hashlib
import io
import json
import os
from pathlib import Path
import stat
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import warnings
import zipfile

import AuditEditorPackageEvidence as reader

SOURCE = 'a' * 40


def encoded(value):
    return json.dumps(value).encode()


def receipt():
    def state(counter):
        return dict(counter=counter, scene=5, entity=7)
    return dict(status='PASS', cycles=32, full_32_cycle_gate=True, actual_ctrl_p=True,
                preserved_mtime_edits=True, stop_cancelled_real_compilation=True,
                exit=0, remaining_owned_job_processes=0,
                observed_children_terminated=[dict(pid=123, name='owned compiler')],
                active_generation_before_faults=3,
                sequence=[dict(version=i, **state(i)) for i in range(33)],
                faults=[dict(kind=kind, generation=3, rejected=True, old_dispatch_continued=True,
                             diagnostic='observed rejection', **state(33 + i))
                        for i, kind in enumerate(('compile', 'restore', 'initialize', 'start'))],
                recovery=dict(version=40, committed=True, **state(37)))


def zipped(files):
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, 'w', zipfile.ZIP_DEFLATED) as archive:
        for name, data in files.items():
            archive.writestr(name, data)
    return stream.getvalue()


def package(source=SOURCE, corrupt=False, bad_sidecar=False, missing=False, extra=False, native=None,
            line_ending='\n'):
    files = {'NexoraEditor.exe': b'synthetic bytes never executed',
             'Runtime/GameRuntime.profile': b'fixture profile', 'Tools/cmake/bin/cmake.exe': b'cmake',
             'Tools/ninja.exe': b'ninja', 'Tools/zig/zig.exe': b'zig',
             'build-info.json': encoded(dict(source_commit=source, configuration='Development',
                 architecture='x64', backend='DX12', game_build_tools=dict(zig='Tools/zig/zig.exe'),
                 build_testing=True))}
    if extra:
        files['Unexpected.exe'] = b'not a public entry'
    files['inventory.json'] = encoded({n:hashlib.sha256(b).hexdigest() for n,b in files.items()})
    if corrupt:
        files['Tools/ninja.exe'] += b'changed after inventory'
    inner = zipped({'NexoraEditor-Windows-x64/' + n:b for n,b in files.items()})
    name = 'NexoraEditor-Windows-x64-' + SOURCE[:12] + '.zip'
    prefix = 'editor-delivery/'
    process = dict(status='PASS', console_attached=False, game_build=True, no_argument_startup=True,
                   no_argument_game=True, extracted_editor_play=True)
    outer = {prefix + name:inner,
             prefix + name + '.sha256':((('0' * 64) if bad_sidecar else
                 hashlib.sha256(inner).hexdigest()) + '  ' + name + line_ending).encode(),
             prefix + 'verification/result.json':encoded(process),
             prefix + 'verification/extracted/result.json':encoded(process),
             prefix + 'verification/extracted/game-build.json':encoded(dict(status='PASS'))}
    if not missing:
        outer[prefix + 'verification/extracted/script-reload/receipt.json'] = encoded(
            receipt() if native is None else native)
    return zipped(outer), inner


def metadata(data):
    return (dict(id=3, head_sha=SOURCE, repository=dict(full_name=reader.REPOSITORY, id=9),
                 status='completed', conclusion='success', run_attempt=1,
                 path='.github/workflows/editor-windows-package.yml', event='workflow_dispatch'),
            dict(id=7, run_id=3, head_sha=SOURCE, status='completed', conclusion='success',
                 name='package', run_attempt=1),
            dict(id=11, name='NexoraEditor-Windows-x64-' + SOURCE, expired=False,
                 size_in_bytes=len(data), digest='sha256:' + hashlib.sha256(data).hexdigest(),
                 workflow_run=dict(id=3, head_sha=SOURCE, repository_id=9, head_repository_id=9)))


class PackageTests(unittest.TestCase):
    def inspect(self, data):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            archive = root / 'original.zip'
            archive.write_bytes(data)
            return reader.inspect_archive(archive, SOURCE, root)

    def test_inner_bytes_hash_inventory_and_complete_receipt(self):
        outer, inner = package()
        report = self.inspect(outer)
        self.assertEqual(report['editor_zip_bytes'], len(inner))
        self.assertEqual(report['editor_zip_sha256'], hashlib.sha256(inner).hexdigest())
        self.assertEqual(report['inventory_files'], 6)
        self.assertEqual(report['build_info']['source_commit'], SOURCE)
        self.assertEqual(len(report['receipts']['verification/extracted/script-reload/receipt.json']
                             ['sequence']), 33)

    def test_foreign_failed_expired_and_other_attempt_metadata(self):
        original = metadata(package()[0])
        cases = [(0, 'head_sha', 'b' * 40), (0, 'status', 'in_progress'),
                 (0, 'conclusion', 'failure'), (0, 'path', '.github/workflows/build.yml'),
                 (0, 'event', 'push'), (1, 'id', 8), (1, 'conclusion', 'failure'),
                 (1, 'name', 'other'), (1, 'run_attempt', 2), (2, 'id', 12),
                 (2, 'expired', True), (2, 'name', 'different'),
                 (2, 'digest', 'missing'), (2, 'size_in_bytes', 0)]
        for index, key, value in cases:
            with self.subTest(index=index, key=key):
                values = copy.deepcopy(original)
                values[index][key] = value
                with self.assertRaises(ValueError):
                    reader.verify_identity(*values, reader.REPOSITORY, SOURCE, 3, 7, 11)
        for key,value in [('id', 4), ('head_sha', 'b' * 40), ('head_repository_id', 12)]:
            values = copy.deepcopy(original)
            values[2]['workflow_run'][key] = value
            with self.assertRaises(ValueError):
                reader.verify_identity(*values, reader.REPOSITORY, SOURCE, 3, 7, 11)

    def test_windows_crlf_sidecar_preserves_bytes_and_strict_framing(self):
        outer, inner = package(line_ending='\r\n')
        report = self.inspect(outer)
        self.assertEqual(report['sidecar'], hashlib.sha256(inner).hexdigest() + '  ' +
                         report['editor_zip_name'] + '\r\n')
        self.assertEqual(report['editor_zip_sha256'], hashlib.sha256(inner).hexdigest())
        for ending in ('\r\r\n', '\n\n', '\nextra', ' \r\n'):
            with self.subTest(ending=ending), self.assertRaises(ValueError):
                self.inspect(package(line_ending=ending)[0])

    def test_partial_reload_reset_handles_faults_and_cleanup(self):
        changes = [lambda r:r.update(cycles=0), lambda r:r.update(full_32_cycle_gate=False),
                   lambda r:r.update(actual_ctrl_p=False), lambda r:r.update(preserved_mtime_edits=False),
                   lambda r:r.update(stop_cancelled_real_compilation=False),
                   lambda r:r.update(remaining_owned_job_processes=1),
                   lambda r:r.update(observed_children_terminated=[]), lambda r:r['sequence'].pop(),
                   lambda r:r['sequence'][3].update(counter=0),
                   lambda r:r['sequence'][3].update(entity=8),
                   lambda r:r['sequence'][0].update(version=False),
                   lambda r:r['faults'][1].update(generation=4),
                   lambda r:r['faults'][1].update(rejected=False),
                   lambda r:r['faults'][1].update(old_dispatch_continued=False),
                   lambda r:r['faults'][1].update(diagnostic=''),
                   lambda r:r['faults'][1].update(counter=1),
                   lambda r:r['recovery'].update(committed=False),
                   lambda r:r['recovery'].update(version=39),
                   lambda r:r['recovery'].update(scene=8)]
        for index, change in enumerate(changes):
            with self.subTest(index=index):
                value = receipt()
                change(value)
                with self.assertRaises(ValueError):
                    reader.verify_reload(value)

    def test_inner_payload_source_sidecar_and_required_members(self):
        for arguments in [dict(source='b' * 40), dict(corrupt=True), dict(bad_sidecar=True),
                          dict(missing=True), dict(extra=True)]:
            with self.subTest(arguments=arguments), self.assertRaises(ValueError):
                self.inspect(package(**arguments)[0])

    def test_unsafe_unused_member_paths(self):
        for name in ['../escape', '/absolute', 'C:/drive', 'a\\backslash', 'a//alias',
                     'a/./alias', 'a/../alias']:
            with self.subTest(name=name), zipfile.ZipFile(io.BytesIO(zipped({name:b'never read'}))) as z:
                with self.assertRaises(ValueError):
                    reader.members(z)
        # ZipInfo retains the original NUL name but truncates its public filename.
        data = zipped({'safeXs': b'unused'}).replace(b'safeXs', b'safe\0s')
        with zipfile.ZipFile(io.BytesIO(data)) as z, self.assertRaises(ValueError):
            reader.members(z)

    def test_symlinks_and_duplicate_windows_names(self):
        for kind in ('symlink', 'duplicate', 'case-alias'):
            stream = io.BytesIO()
            with warnings.catch_warnings():
                warnings.simplefilter('ignore', UserWarning)
                with zipfile.ZipFile(stream, 'w') as z:
                    if kind == 'symlink':
                        info = zipfile.ZipInfo('link')
                        info.external_attr = (stat.S_IFLNK | 0o777) << 16
                        z.writestr(info, '../../other')
                    else:
                        z.writestr('same', 'first')
                        z.writestr('same' if kind == 'duplicate' else 'Same', 'second')
            with zipfile.ZipFile(io.BytesIO(stream.getvalue())) as z, self.assertRaises(ValueError):
                reader.members(z)

    def test_duplicate_nonfinite_or_nonobject_json(self):
        for data in (b'{"x":1,"x":2}', b'{"x":NaN}', b'[]'):
            with self.assertRaises(ValueError):
                reader.json_object(data)

    def test_archive_and_json_resource_bounds(self):
        for key in ('MAX_JSON', 'MAX_ENTRIES', 'MAX_EXPANDED', 'MAX_ARCHIVE'):
            with self.subTest(key=key), patch.object(reader, key, 1), self.assertRaises(ValueError):
                self.inspect(package()[0])

    def test_download_raw_bytes_and_explicit_cli_opt_in_only(self):
        raw = b'PK\x03\x04\x1b\x07original archive bytes'
        for opt_in in (False, True):
            with self.subTest(opt_in=opt_in), tempfile.TemporaryDirectory() as temporary:
                path = Path(temporary) / 'artifact.zip'
                def download(command, **kwargs):
                    if opt_in and '--allow-escape-sequences' not in command:
                        kwargs['stdout'].write(b'partial rejected bytes')
                        return subprocess.CompletedProcess(command, 1, stderr=(
                            b'the response contains terminal escape sequences; '
                            b'pass --allow-escape-sequences to output it anyway\n'))
                    kwargs['stdout'].write(raw)
                    return subprocess.CompletedProcess(command, 0, stderr=b'')
                with patch.object(reader.subprocess, 'run', side_effect=download) as call:
                    errors = reader.download_artifact(reader.REPOSITORY, 11, path)
                self.assertEqual(path.read_bytes(), raw)
                self.assertEqual(len(errors), int(opt_in))
                self.assertEqual(call.call_count, 1 + int(opt_in))
        with tempfile.TemporaryDirectory() as temporary, patch.dict(os.environ, {'GH_TOKEN':'secret'}):
            with patch.object(reader.subprocess, 'run', return_value=subprocess.CompletedProcess(
                    [], 1, stderr=b'secret https://example.test/blob?sig=private Forbidden')) as call:
                with self.assertRaises(ValueError) as error:
                    reader.download_artifact(reader.REPOSITORY, 11, Path(temporary) / 'original.zip')
                self.assertEqual(call.call_count, 1)
                self.assertNotIn('sig=private', str(error.exception))
                self.assertNotIn('secret', str(error.exception))

    def test_audit_text_only_identity_redaction_and_no_retained_archives(self):
        native = receipt()
        native['faults'][0]['diagnostic'] = 'fixture-secret \x1b\x07 observed rejection'
        data, _ = package(native=native)
        with tempfile.TemporaryDirectory() as temporary:
            output, console = Path(temporary) / 'output', io.StringIO()
            def download(repository, artifact_id, path):
                path.write_bytes(data)
                return []
            with patch.object(reader, 'api', side_effect=metadata(data)), \
                 patch.object(reader, 'download_artifact', side_effect=download), \
                 patch.dict(os.environ, {'GITHUB_SHA':'b' * 40, 'GH_TOKEN':'fixture-secret'}), \
                 contextlib.redirect_stdout(console):
                reader.audit(reader.REPOSITORY, 3, SOURCE, 7, 11, output)
            report = json.loads(console.getvalue())
            self.assertTrue(report['audit_only'])
            self.assertTrue(report['archive_bytes_inspected_in_collector'])
            self.assertFalse(report['native_tests_executed'])
            self.assertFalse(report['rendered_images_inspected'])
            self.assertEqual(report['original_source_sha'], SOURCE)
            self.assertEqual(report['collector_source_sha'], 'b' * 40)
            self.assertEqual(report['original_job_conclusion'], 'success')
            self.assertEqual(report['artifact_sha256'], hashlib.sha256(data).hexdigest())
            self.assertFalse(list(output.rglob('*.zip')))
            for text in ('fixture-secret', '\x1b', '\x07'):
                self.assertNotIn(text, console.getvalue())

    def test_corrupt_download_preserves_original_conclusion_without_success(self):
        data, _ = package()
        for field,value in [('digest', 'sha256:' + '0' * 64), ('size_in_bytes', len(data) + 1)]:
            values = list(metadata(data))
            values[2][field] = value
            with self.subTest(field=field), tempfile.TemporaryDirectory() as temporary:
                output = Path(temporary) / 'output'
                def download(repository, artifact_id, path):
                    path.write_bytes(data)
                    return []
                with patch.object(reader, 'api', side_effect=values), \
                     patch.object(reader, 'download_artifact', side_effect=download):
                    with self.assertRaises(ValueError):
                        reader.audit(reader.REPOSITORY, 3, SOURCE, 7, 11, output)
                self.assertEqual(json.loads((output / 'producer.json').read_text())
                                 ['original_job_conclusion'], 'success')
                self.assertFalse((output / 'summary.json').exists())

    def test_invalid_arguments_make_no_requests(self):
        for args in [('other/repo', 3, SOURCE, 7, 11), (reader.REPOSITORY, 3, 'branch-name', 7, 11),
                     (reader.REPOSITORY, 3, SOURCE, True, 11)]:
            with tempfile.TemporaryDirectory() as temporary, patch.object(reader, 'api') as call:
                with self.assertRaises(ValueError):
                    reader.audit(*args, Path(temporary) / 'output')
                call.assert_not_called()


if __name__ == '__main__':
    unittest.main()
