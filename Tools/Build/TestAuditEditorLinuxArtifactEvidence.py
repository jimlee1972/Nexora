"""Synthetic Linux artifact guards; no native execution or network calls."""
import contextlib
import copy
import hashlib
import io
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import AuditEditorLinuxArtifactEvidence as reader

SOURCE = 'a' * 40
OWNER = 'Linux subreaper descendants; PID/starttime/UID checked per signal'


def fixture():
    captures = {f'interleaved-{n}.png': b'synthetic capture ' + str(n).encode()
                for n in (1, 2, 3, 4, 'recovered')}
    value = dict(passed=True, readonly=False, scope='configured Editor SDK source/animation/pool adoption',
                 rejected_reloads=[dict(code=5, fault='hidden pool during source reimport')],
                 sdk_compiled_from_saved_settings=True, authoring_unchanged=True,
                 half_frame_clock_preserved=True, corrupt_and_missing_retained=True,
                 reimport_publications=13, interleaved=dict(successful_replacements=5,
                 reimport_publications=13, identities_unchanged=True,
                 independent_source_pool_and_3d_pixels=True, old_module_continued=True,
                 failed_imports=['corrupt Atlas', 'missing Sprite source'],
                 retired_library_finalizers=[[str(n), '-1', '-1', '-1'] for n in range(6)],
                 cycles=[dict(code=n, old_ticks_before=n, old_ticks_after=n+1,
                              source_publications=2*n, mask_sha256='b'*64) for n in range(1, 5)]),
                 reloads=[dict(code=n, accepted=i, runtime_generation=i+1, ticks=2**60+i,
                               scene='7', ids='11,12', pool='9:10:11')
                          for i, n in enumerate((0, 1, 2, 3, 4, 6))],
                 captures=[dict(file=n, sha256=hashlib.sha256(b).hexdigest())
                           for n,b in captures.items()])
    files = {reader.INTERLEAVED_ROOT + 'source-services-123/' + n:b for n,b in captures.items()}
    files[reader.INTERLEAVED_ROOT + 'source-services-123/receipt.json'] = json.dumps(value).encode()
    for name in reader.SCOPES:
        files[reader.SCOPE_ROOT + name + '-123-456.json'] = json.dumps(dict(name=name,
            original_exit=0, exit_code=0, interrupted=None, error=None, leftover_descendants=[],
            cleanup_survivors=[], ownership=OWNER)).encode()
    return value, files


def encoded(files):
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, 'w', zipfile.ZIP_DEFLATED) as archive:
        for name, data in files.items():
            archive.writestr(name, data)
    return stream.getvalue()


def metadata(data):
    return [dict(id=3, head_sha=SOURCE, repository=dict(full_name=reader.REPOSITORY, id=9),
                 status='completed', conclusion='success', run_attempt=1,
                 path='.github/workflows/build.yml', event='workflow_dispatch'),
            dict(id=7, run_id=3, head_sha=SOURCE, status='completed', conclusion='success',
                 name='Editor Linux display acceptance (Xvfb)', run_attempt=1),
            dict(id=11, name='editor-linux-validation-logs', expired=False, size_in_bytes=len(data),
                 digest='sha256:'+hashlib.sha256(data).hexdigest(),
                 workflow_run=dict(id=3, head_sha=SOURCE, repository_id=9, head_repository_id=9))]


class LinuxArtifactTests(unittest.TestCase):
    def inspect(self, files):
        with tempfile.TemporaryDirectory() as temporary:
            p=Path(temporary)/'original.zip';p.write_bytes(encoded(files))
            return reader.inspect_archive(p)

    def test_actual_member_hashes_four_scopes_and_exact_large_counters(self):
        value, files = fixture()
        report=self.inspect(files)
        self.assertEqual(report['interleaved_receipt'], value)
        self.assertEqual(report['interleaved_receipt']['reloads'][0]['ticks'], 2**60)
        self.assertEqual(set(report['process_scopes']), reader.SCOPES)
        self.assertEqual(len(report['receipt_sha256']), 5)
        self.assertEqual(len(report['capture_sha256']), 5)
        self.assertFalse(report['rendered_images_inspected'])

    def test_foreign_failed_incomplete_and_cross_role_metadata(self):
        original=metadata(encoded(fixture()[1]))
        reader.verify_identity(*original,SOURCE,3,7,11)
        cases=[(0,'head_sha','b'*40),(0,'conclusion','failure'),(0,'status','in_progress'),
               (0,'event','push'),(0,'path','.github/workflows/editor-windows-package.yml'),
               (1,'id',8),(1,'run_attempt',2),(1,'conclusion','failure'),
               (1,'name','desktop (ubuntu-latest, linux-development)'),
               (2,'id',12),(2,'expired',True),(2,'digest','absent'),(2,'size_in_bytes',0),
               (2,'name','other')]
        for index,key,value in cases:
            with self.subTest(index=index,key=key),self.assertRaises(ValueError):
                r=copy.deepcopy(original);r[index][key]=value
                reader.verify_identity(*r,SOURCE,3,7,11)
        for key,value in [('id',4),('head_sha','b'*40),('head_repository_id',10)]:
            r=copy.deepcopy(original);r[2]['workflow_run'][key]=value
            with self.assertRaises(ValueError):reader.verify_identity(*r,SOURCE,3,7,11)
        original[1]['name']='desktop (ubuntu-latest, linux-development)'
        original[2]['name']='showcase-linux-development-package-evidence'
        reader.verify_identity(*original,SOURCE,3,7,11)

    def test_process_failures_partial_receipts_and_wrong_directory_inventory(self):
        _,files=fixture();name=next(n for n in files if n.startswith(reader.SCOPE_ROOT))
        original=json.loads(files[name])
        for key,value in [('original_exit',1),('exit_code',False),('interrupted',15),('error','failure'),
                          ('leftover_descendants',[dict(pid=9)]),('cleanup_survivors',[dict(pid=9)]),
                          ('ownership','unknown'),('name','other')]:
            r=copy.deepcopy(original);r[key]=value
            with self.subTest(key=key),self.assertRaises(ValueError):reader.verify_scope(r)
        for key in original:
            r=copy.deepcopy(original);r.pop(key)
            with self.subTest(missing=key),self.assertRaises(ValueError):reader.verify_scope(r)
        for mutation in ('missing','extra','renamed'):
            r=copy.deepcopy(files)
            if mutation=='missing':r.pop(name)
            elif mutation=='extra':r[reader.SCOPE_ROOT+'unexpected.txt']=b'not a receipt'
            else:r[name.replace('-123-456','-invalid')]=r.pop(name)
            with self.subTest(mutation=mutation),self.assertRaises(ValueError):self.inspect(r)

    def test_interleaved_rejection_recovery_counter_and_identity_guards(self):
        changes=[lambda r:r.update(passed=False),lambda r:r.update(half_frame_clock_preserved=False),
                 lambda r:r.update(corrupt_and_missing_retained=False),
                 lambda r:r.update(reimport_publications=12),
                 lambda r:r.update(readonly=True),lambda r:r.update(rejected_reloads=[]),
                 lambda r:r['interleaved'].update(retired_library_finalizers=[]),
                 lambda r:r['interleaved'].update(successful_replacements=4),
                 lambda r:r['interleaved'].update(reimport_publications=12),
                 lambda r:r['interleaved'].update(old_module_continued=False),
                 lambda r:r['interleaved'].update(failed_imports=[]),
                 lambda r:r['interleaved']['cycles'].pop(),
                 lambda r:r['interleaved']['cycles'][0].update(old_ticks_after=0),
                 lambda r:r['reloads'].pop(),lambda r:r['reloads'][-1].update(code=5),
                 lambda r:r['reloads'][-1].update(accepted=4),
                 lambda r:r['reloads'][-1].update(ticks=1),
                 lambda r:r['reloads'][-1].update(pool='1:2:3')]
        for index,change in enumerate(changes):
            value,_=fixture();change(value)
            with self.subTest(index=index),self.assertRaises(ValueError):reader.verify_interleaved(value)

    def test_interleaved_does_not_claim_reimport_only_reopen(self):
        value,_=fixture()
        self.assertNotIn('saved_reopen_verified',value)
        reader.verify_interleaved(value)
        # The original producer sets saved_reopen_verified only under --reimport.
        self.assertTrue(self.inspect(fixture()[1])['interleaved_receipt']['passed'])

    def test_capture_missing_corrupt_duplicate_traversal_and_bounds(self):
        receipt=reader.INTERLEAVED_ROOT+'source-services-123/receipt.json'
        for mode in ('missing','corrupt','duplicate','unsafe','bound'):
            value,files=fixture();capture=reader.INTERLEAVED_ROOT+'source-services-123/interleaved-1.png'
            if mode=='missing':files.pop(capture)
            elif mode=='corrupt':files[capture]+=b'changed'
            elif mode=='duplicate':value['captures'].append(value['captures'][0])
            elif mode=='unsafe':value['captures'][0]['file']='../escape.png'
            files[receipt]=json.dumps(value).encode()
            with self.subTest(mode=mode),patch.object(reader,'MAX_CAPTURE',1 if mode=='bound' else 64*1024**2):
                with self.assertRaises(ValueError):self.inspect(files)

    def test_wrong_receipt_path_and_archive_path_rejected(self):
        _,files=fixture();name=reader.INTERLEAVED_ROOT+'source-services-123/receipt.json'
        for target in (reader.INTERLEAVED_ROOT+'receipt.json','../escape'):
            r=copy.deepcopy(files);r[target]=r.pop(name)
            with self.subTest(target=target),self.assertRaises(ValueError):self.inspect(r)

    def test_audit_text_only_original_identity_and_archive_cleanup(self):
        data=encoded(fixture()[1]);meta=metadata(data);paths=[]
        def download(repository,artifact,path):paths.append(path);path.write_bytes(data);return []
        with tempfile.TemporaryDirectory() as temporary,patch.dict(os.environ,
                {'GITHUB_REPOSITORY':reader.REPOSITORY,'GITHUB_SHA':'b'*40}):
            output=Path(temporary)/'text';console=io.StringIO()
            with patch.object(reader,'api',side_effect=meta),patch.object(reader,'download_artifact',
                    side_effect=download),contextlib.redirect_stdout(console):
                reader.audit(SOURCE,3,7,11,output)
            report=json.loads((output/'summary.json').read_text())
            self.assertEqual(report['original_source_sha'],SOURCE)
            self.assertEqual(report['collector_source_sha'],'b'*40)
            self.assertFalse(report['native_tests_executed'])
            self.assertFalse(report['rendered_images_inspected'])
            self.assertFalse(any(p.exists() for p in paths))
            self.assertNotIn('\x1b',console.getvalue())
            self.assertNotIn(b'PK\x03\x04',console.getvalue().encode())

    def test_original_failure_preserved_and_outer_digest_precedes_inspection(self):
        data=encoded(fixture()[1])
        for failure in ('original','digest'):
            meta=metadata(data)
            if failure=='original':meta[0]['conclusion']='failure'
            else:meta[2]['digest']='sha256:'+'0'*64
            with tempfile.TemporaryDirectory() as temporary,patch.dict(os.environ,
                    {'GITHUB_REPOSITORY':reader.REPOSITORY}):
                output=Path(temporary)/'text'
                def download(repository,artifact,path):path.write_bytes(data);return []
                with patch.object(reader,'api',side_effect=meta),patch.object(reader,'download_artifact',
                        side_effect=download) as call,patch.object(reader,'inspect_archive') as inspect:
                    with self.assertRaises(ValueError):reader.audit(SOURCE,3,7,11,output)
                    inspect.assert_not_called()
                    self.assertEqual(call.call_count,int(failure=='digest'))
                identity=json.loads((output/'producer.json').read_text())
                self.assertEqual(identity['original_run_conclusion'],meta[0]['conclusion'])


if __name__ == '__main__':
    unittest.main()
