"""Synthetic full source-workflow receipt checks; no native or network execution."""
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

import AuditEditorLinuxArtifactEvidence as base
import AuditEditorSourceWorkflowEvidence as reader
from TestAuditEditorLinuxArtifactEvidence import SOURCE, encoded, fixture, metadata


def common(readonly=True):
    return dict(passed=True, scope='configured Editor SDK source/animation/pool adoption',
                readonly=readonly, sdk_compiled_from_saved_settings=True, authoring_unchanged=True,
                pool_handle='1:0:1', source_hashes={'Content/Main.scene':'a'*64},
                phases=[dict(phase=n, commits=(1,1,2,3,4)[n], visible=5 if n==2 else 3,
                             viewport=[0,0,100,80], colors=[10,20,30,40],
                             mask_sha256='b'*64, independent_3d_pixels=36) for n in range(5)])


def sdk():
    value=common()
    value.update(actual_native_replacements=33, state_codec_payload_bytes=80,
                 obsolete_result_discarded=True, stop_cancelled_compilation=True,
                 reloads=[dict(code=n,accepted=n,runtime_generation=n+1,ticks=2**60+n,
                               scene='1',ids='2,3',pool='1:0:1') for n in range(34)],
                 rejected_reloads=[dict(code=c,fault=f,compile=i) for c,f,i in
                    ((101,0,True),(102,1,False),(103,2,False),(104,3,False),(106,6,False),(107,7,False))]
                    +[dict(code=34,fault='old Capture write')],
                 retired_library_finalizers=[[str(n),'-1','-1','-1'] for n in range(33)])
    return value


def reimport():
    value=common(False)
    value.update(reimport_publications=70,corrupt_and_missing_retained=True,
                 half_frame_clock_preserved=True,reimported_sdk_build_verified=True,
                 saved_reopen_verified=True,
                 reimports=[dict(cycle=n,publications=2*n,pivot=2+n%2,alternate=bool(n%2),
                                 mask_sha256='b'*64,independent_3d_pixels=36) for n in range(1,33)])
    return value


def all_files():
    files=fixture()[1]
    for role,value in [('services',common()),('reload',sdk()),('reimport',reimport())]:
        prefix=f'artifacts/editor-packaged-source-{role}/source-services-123/'
        images={f'phase-{n}.png':b'never rendered '+str(n).encode() for n in range(5)}
        value['captures']=[dict(file=n,sha256=hashlib.sha256(b).hexdigest()) for n,b in images.items()]
        value['unrelated_log_blob']='excluded-field \x1b\x07 not evidence'
        files.update({prefix+n:b for n,b in images.items()})
        files[prefix+'receipt.json']=json.dumps(value).encode()
    return files


class SourceWorkflowTests(unittest.TestCase):
    def inspect(self,files):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'artifact.zip';path.write_bytes(encoded(files))
            return reader.inspect_source_workflows(path)

    def test_three_original_workflows_and_capture_hashes(self):
        report=self.inspect(all_files());observed=report['source_workflow_observations']
        self.assertEqual(set(observed),{'services','reload','reimport'})
        self.assertEqual(len(observed['reload']['reloads']),34)
        self.assertEqual(observed['reload']['reloads'][-1]['ticks'],2**60+33)
        self.assertEqual(len(observed['reimport']['reimports']),32)
        self.assertEqual(observed['reimport']['reimport_publications'],70)
        self.assertEqual(len(report['source_workflow_receipt_sha256']),3)
        self.assertTrue(all(len(v)==5 for v in report['source_workflow_capture_sha256'].values()))
        self.assertNotIn('unrelated_log_blob',observed['reload'])
        self.assertNotIn('saved_reopen_verified',observed['reload'])

    def test_sdk_partial_resets_rejects_codec_finalizers_and_stop(self):
        changes=[lambda v:v.update(actual_native_replacements=32),
                 lambda v:v.update(state_codec_payload_bytes=79),
                 lambda v:v.update(obsolete_result_discarded=False),
                 lambda v:v.update(stop_cancelled_compilation=False),
                 lambda v:v['reloads'].pop(),lambda v:v['reloads'][-1].update(ticks=1),
                 lambda v:v['reloads'][-1].update(runtime_generation=1),
                 lambda v:v['reloads'][-1].update(ids='8,9'),
                 lambda v:v['reloads'][-1].update(pool='2:0:1'),
                 lambda v:v['rejected_reloads'].pop(),
                 lambda v:v['rejected_reloads'][0].update(compile=1),
                 lambda v:v['retired_library_finalizers'].pop()]
        for i,change in enumerate(changes):
            value=sdk();change(value)
            with self.subTest(i=i),self.assertRaises(ValueError):reader.verify_sdk(value)

    def test_reimport_partial_clock_reopen_and_original_cycle_contract(self):
        changes=[lambda v:v.update(reimport_publications=69),
                 lambda v:v.update(half_frame_clock_preserved=False),
                 lambda v:v.update(corrupt_and_missing_retained=False),
                 lambda v:v.update(reimported_sdk_build_verified=False),
                 lambda v:v.update(saved_reopen_verified=False),lambda v:v['reimports'].pop(),
                 lambda v:v['reimports'][-1].update(publications=1),
                 lambda v:v['reimports'][-1].update(pivot=99),
                 lambda v:v['reimports'][-1].update(alternate=0),
                 lambda v:v['reimports'][-1].update(independent_3d_pixels=1)]
        for i,change in enumerate(changes):
            value=reimport();change(value)
            with self.subTest(i=i),self.assertRaises(ValueError):reader.verify_reimport(value)

    def test_common_phase_authoring_and_ownership_observations(self):
        changes=[lambda v:v.update(readonly=False),lambda v:v.update(authoring_unchanged=False),
                 lambda v:v.update(source_hashes={}),lambda v:v.update(failure={'message':'original'}),
                 lambda v:v['phases'].pop(),lambda v:v['phases'][0].update(commits=True),
                 lambda v:v['phases'][2].update(visible=3),
                 lambda v:v['phases'][0].update(independent_3d_pixels=0),
                 lambda v:v['phases'][0].update(mask_sha256='invalid'),
                 lambda v:v['phases'][0].update(colors=[9000,0,0,0])]
        for i,change in enumerate(changes):
            value=common();change(value)
            with self.subTest(i=i),self.assertRaises(ValueError):reader.verify_common(value,True)

    def test_missing_duplicate_and_corrupt_original_archive_members(self):
        root='artifacts/editor-packaged-source-reload/source-services-123/'
        for kind in ('missing','duplicate','corrupt','unsafe','bound'):
            files=all_files()
            if kind=='missing':files.pop(root+'receipt.json')
            elif kind=='duplicate':files[root.replace('123','456')+'receipt.json']=files[root+'receipt.json']
            elif kind=='corrupt':files[root+'phase-0.png']+=b'changed'
            elif kind=='unsafe':
                v=json.loads(files[root+'receipt.json']);v['captures'][0]['file']='../escape.png'
                files[root+'receipt.json']=json.dumps(v).encode()
            with self.subTest(kind=kind),patch.object(reader,'MAX_CAPTURE',1 if kind=='bound' else 64*1024**2):
                with self.assertRaises(ValueError):self.inspect(files)

    def test_full_mode_preserves_identity_limits_and_text_only_output(self):
        data=encoded(all_files());paths=[]
        def download(repository,artifact,path):paths.append(path);path.write_bytes(data);return []
        with tempfile.TemporaryDirectory() as temporary,patch.dict(os.environ,
                {'GITHUB_REPOSITORY':base.REPOSITORY,'GITHUB_SHA':'b'*40}):
            output=Path(temporary)/'text';console=io.StringIO()
            with patch.object(base,'api',side_effect=metadata(data)),patch.object(base,'download_artifact',
                    side_effect=download),contextlib.redirect_stdout(console):
                base.audit(SOURCE,3,7,11,output,full_source_workflows=True)
            report=json.loads((output/'summary.json').read_text())
            self.assertEqual(report['original_source_sha'],SOURCE)
            self.assertFalse(report['native_tests_executed'])
            self.assertFalse(report['rendered_images_inspected'])
            self.assertEqual(len(set(report['receipt_sha256'])|set(report['source_workflow_receipt_sha256'])),8)
            self.assertEqual(set(report['source_workflow_observations']),{'services','reload','reimport'})
            self.assertNotIn('unrelated_log_blob',console.getvalue())
            self.assertNotIn('\x1b',console.getvalue())
            self.assertFalse(any(p.exists() for p in paths))


if __name__ == '__main__':
    unittest.main()
