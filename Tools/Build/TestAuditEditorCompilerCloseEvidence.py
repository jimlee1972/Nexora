"""Synthetic provenance/archive guards for native compiler-close receipts; no native execution."""
import contextlib
import copy
import io
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import AuditEditorCompilerCloseEvidence as reader
from NativeCompilerOwnershipTests import receipt
from TestAuditEditorLinuxArtifactEvidence import SOURCE, encoded, metadata

RECEIPT = reader.RECEIPTS+'compiler-close-123/receipt.json'
SCOPE = reader.SCOPES+'compiler-close-123-456.json'


def files():
    value=receipt();value['unrelated_log_blob']='not evidence \x1b\x07'
    scope=dict(name='compiler-close',original_exit=0,exit_code=0,interrupted=None,error=None,
               leftover_descendants=[],cleanup_survivors=[],
               ownership='Linux subreaper descendants; PID/starttime/UID checked per signal')
    return {RECEIPT:json.dumps(value).encode(),SCOPE:json.dumps(scope).encode()}


class CompilerCloseArchiveTests(unittest.TestCase):
    def inspect(self,values):
        with tempfile.TemporaryDirectory() as temporary:
            path=Path(temporary)/'original.zip';path.write_bytes(encoded(values))
            return reader.inspect_archive(path)

    def test_actual_two_json_hashes_and_checked_projection(self):
        report=self.inspect(files())
        self.assertEqual(len(report['receipt_sha256']),2)
        self.assertEqual(report['receipt_observations']['compiler']['chain'][-1]['pid'],12)
        self.assertNotIn('unrelated_log_blob',report['receipt_observations'])
        self.assertEqual(report['process_scope']['leftover_descendants'],[])

    def test_exact_full_and_focused_original_workflow_roles(self):
        data=encoded(files())
        for (artifact_name,job_name),workflow in reader.ROLES.items():
            run,job,artifact=metadata(data);run['path']=workflow;job['name']=job_name;artifact['name']=artifact_name
            reader.verify_identity(run,job,artifact,SOURCE,3,7,11)
            run['path']='.github/workflows/other.yml'
            with self.assertRaises(ValueError):reader.verify_identity(run,job,artifact,SOURCE,3,7,11)

    def test_foreign_partial_failed_attempt_and_artifact_metadata(self):
        original=metadata(encoded(files()))
        changes=[(0,'head_sha','b'*40),(0,'conclusion','failure'),(0,'status','in_progress'),
                 (0,'event','push'),(1,'id',99),(1,'run_attempt',2),(1,'conclusion','failure'),(1,'status','in_progress'),
                 (2,'id',99),(2,'expired',True),(2,'name','other'),(2,'size_in_bytes',0),
                 (2,'digest','sha256:invalid')]
        for i,key,value in changes:
            values=copy.deepcopy(original);values[i][key]=value
            with self.subTest(i=i,key=key),self.assertRaises(ValueError):
                reader.verify_identity(*values,SOURCE,3,7,11)
        for key,value in [('id',99),('head_sha','b'*40),('head_repository_id',99)]:
            values=copy.deepcopy(original);values[2]['workflow_run'][key]=value
            with self.subTest(key=key),self.assertRaises(ValueError):reader.verify_identity(*values,SOURCE,3,7,11)

    def test_missing_duplicate_noncanonical_and_unsafe_members(self):
        for mode in ('missing','duplicate','scope','unsafe','path','extra'):
            values=files()
            if mode=='missing':values.pop(SCOPE)
            elif mode=='duplicate':values[RECEIPT.replace('123','124')]=values[RECEIPT]
            elif mode=='scope':values[SCOPE.replace('123','124')]=values[SCOPE]
            elif mode=='unsafe':values['../escape.json']=b'{}'
            elif mode=='extra':values[reader.RECEIPTS+'other.json']=b'{}'
            else:values[RECEIPT.replace('compiler-close-123','invalid')]=values.pop(RECEIPT)
            with self.subTest(mode=mode),self.assertRaises(ValueError):self.inspect(values)

    def test_failed_partial_reused_and_supervisor_cleanup_receipts(self):
        for mode in ('failure','late','uid','reused','cleanup','partial','exit','bool'):
            values=files();native=json.loads(values[RECEIPT]);scope=json.loads(values[SCOPE])
            if mode=='failure':native['passed']=False
            elif mode=='late':native['admissions_after_close'].append(['1','2'])
            elif mode=='uid':native['compiler']['chain'][-1]['uid']=99
            elif mode=='reused':native['compiler']['chain'][0]['start']+=1
            elif mode=='cleanup':scope['leftover_descendants']=[dict(pid=12)]
            elif mode=='partial':scope.pop('error')
            elif mode=='exit':scope['original_exit']=1
            else:scope['exit_code']=False
            values[RECEIPT]=json.dumps(native).encode();values[SCOPE]=json.dumps(scope).encode()
            with self.subTest(mode=mode),self.assertRaises(ValueError):self.inspect(values)

    def test_success_is_text_only_and_private_download_is_removed(self):
        data=encoded(files());paths=[]
        def download(repository,artifact,path):paths.append(path);path.write_bytes(data);return []
        with tempfile.TemporaryDirectory() as temporary,patch.dict(os.environ,
                {'GITHUB_REPOSITORY':reader.REPOSITORY,'GITHUB_SHA':'b'*40}):
            console=io.StringIO();output=Path(temporary)/'text'
            with patch.object(reader,'api',side_effect=metadata(data)),patch.object(reader,'download_artifact',side_effect=download),contextlib.redirect_stdout(console):
                reader.audit(SOURCE,3,7,11,output)
            value=json.loads((output/'summary.json').read_text())
            self.assertEqual(value['original_source_sha'],SOURCE)
            self.assertEqual(value['collector_source_sha'],'b'*40)
            self.assertFalse(value['native_tests_executed']);self.assertFalse(value['rendered_images_inspected'])
            self.assertNotIn('unrelated_log_blob',console.getvalue());self.assertNotIn('\x1b',console.getvalue())
            self.assertFalse(any(path.exists() for path in paths))

    def test_original_failure_preserved_and_digest_before_inspection(self):
        data=encoded(files())
        for mode in ('original','digest'):
            meta=metadata(data)
            if mode=='original':meta[0]['conclusion']='failure'
            else:meta[2]['digest']='sha256:'+'0'*64
            def download(repository,artifact,path):path.write_bytes(data);return []
            with tempfile.TemporaryDirectory() as temporary,patch.dict(os.environ,{'GITHUB_REPOSITORY':reader.REPOSITORY}):
                output=Path(temporary)/'text'
                with patch.object(reader,'api',side_effect=meta),patch.object(reader,'download_artifact',side_effect=download) as read,patch.object(reader,'inspect_archive') as inspect:
                    with self.assertRaises(ValueError):reader.audit(SOURCE,3,7,11,output)
                    inspect.assert_not_called();self.assertEqual(read.call_count,int(mode=='digest'))
                self.assertEqual(json.loads((output/'producer.json').read_text())['original_run_conclusion'],meta[0]['conclusion'])


if __name__ == '__main__':
    unittest.main()
