"""Pure ownership/evidence negative guards; never launch an Editor or compiler."""
import copy
import hashlib
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import NativeCompilerOwnership as owner


def chain(source='/tmp/nexora-script-123/source/Scripts/game.zig'):
    return [dict(pid=10, parent=1, start=100, uid=7, state='S', executable='/tools/Editor',
                 argv=['/tools/Editor','--play']),
            dict(pid=11, parent=10, start=110, uid=7, state='S', executable='/tools/cmake',
                 argv=['/tools/cmake','--build','/tmp/nexora-script-123/compile']),
            dict(pid=12, parent=11, start=120, uid=7, state='R', executable='/tools/zig',
                 argv=['/tools/zig','build-lib','-Mgame='+source])]


def receipt():
    rows = chain()
    expected = {'Main.scene':'a'*64, 'Scripts/game.zig':'b'*64}
    return dict(schema=1, passed=True, cleanup_errors=[],
                scope='native Editor close while canonical SDK compiler alive',
                actions=['launch-play','save-generation-1','WM_DELETE_WINDOW'],
                editor_exit=0, exit_reason='native-close', compiler_live_after_editor_exit=False,
                initial_live=dict(code=0, accepted=0, ticks=1, generation=1),
                admissions_before_close=[['1','1']], admissions_after_close=[['1','1']],
                late_generation_dispatched=False,
                authored_before_edit={'Main.scene':'a'*64,'Scripts/game.zig':'c'*64},
                authored_expected=expected, authored_after_close=copy.deepcopy(expected),
                compiler=dict(chain=rows, editor_identity=copy.deepcopy(rows[0]),
                    editor_executable='/tools/Editor', zig_executable='/tools/zig',
                    compiled_script_sha256='b'*64, observed_monotonic_ns=1_000_000_000),
                close_requested_monotonic_ns=1_000_010_000,
                editor_exited_monotonic_ns=2_000_000_000)


class OwnershipTests(unittest.TestCase):
    def test_complete_live_chain_and_exact_large_identity(self):
        rows = chain();rows[0]['start']=2**60
        rows[1]['start']=2**60+1;rows[2]['start']=2**60+2
        self.assertTrue(owner.validate_chain(rows,rows[0],'/tools/Editor','/tools/zig').endswith('game.zig'))

    def test_foreign_reused_dead_stopped_broken_and_partial_chains(self):
        changes=[lambda r:r[2].update(uid=8),lambda r:r[2].update(parent=1),
                 lambda r:r[2].update(start=90),lambda r:r[2].update(state='Z'),
                 lambda r:r[2].update(state='T'),lambda r:r[0].update(pid=99),
                 lambda r:r[2].update(pid=11),lambda r:r[2].update(start=True),
                 lambda r:r[2].pop('parent'),lambda r:r.pop(1)]
        for i,change in enumerate(changes):
            rows=chain();expected=copy.deepcopy(rows[0]);change(rows)
            with self.subTest(i=i),self.assertRaises(ValueError):
                owner.validate_chain(rows,expected,'/tools/Editor','/tools/zig')

    def test_compiler_executable_phase_and_source_are_not_progress_strings(self):
        changes=[lambda r:r[-1].update(executable='/tools/cmake'),
                 lambda r:r[-1].update(argv=['/tools/zig','version','progress']),
                 lambda r:r[-1].update(argv=['/tools/zig','build-lib','-Mgame=relative/game.zig']),
                 lambda r:r[-1]['argv'].append('-Mgame=/tmp/source/Scripts/game.zig'),
                 lambda r:r[-1]['argv'].append('a'*owner.MAX_COMMAND)]
        for i,change in enumerate(changes):
            rows=chain();change(rows)
            with self.subTest(i=i),self.assertRaises(ValueError):
                owner.validate_chain(rows,rows[0],'/tools/Editor','/tools/zig')

    def test_actual_saved_bytes_and_only_owned_commands_are_observed(self):
        with tempfile.TemporaryDirectory() as temporary:
            source=Path(temporary)/'source/Scripts/game.zig';source.parent.mkdir(parents=True)
            source.write_bytes(b'saved generation1');rows=chain(str(source));records={r['pid']:r for r in rows}
            records[99]=dict(rows[-1],pid=99,parent=1)
            with patch.object(owner.Path,'glob',return_value=[Path('/proc')/str(p) for p in records]),\
                 patch.object(owner,'read_identity',side_effect=lambda pid:records.get(pid)),\
                 patch.object(owner,'read_process',side_effect=lambda pid:copy.deepcopy(records.get(pid))) as read:
                sample=owner.observe_compiler(rows[0],'/tools/Editor','/tools/zig',hashlib.sha256(source.read_bytes()).hexdigest())
            self.assertEqual([r['pid'] for r in sample['chain']],[10,11,12])
            self.assertNotIn(99,[call.args[0] for call in read.call_args_list])

    def test_old_source_and_pid_reuse_between_readbacks_never_accept(self):
        for mode in ('source','reuse'):
            with self.subTest(mode=mode),tempfile.TemporaryDirectory() as temporary:
                source=Path(temporary)/'source/Scripts/game.zig';source.parent.mkdir(parents=True);source.write_bytes(b'new')
                rows=chain(str(source));records={r['pid']:r for r in rows};reads=[]
                def read(pid):
                    row=copy.deepcopy(records.get(pid));reads.append(pid)
                    if mode=='reuse' and pid==12 and reads.count(12)>1:row['start']+=1
                    return row
                with patch.object(owner.Path,'glob',return_value=[Path('/proc')/str(p) for p in records]),\
                     patch.object(owner,'read_identity',side_effect=lambda pid:records.get(pid)),\
                     patch.object(owner,'read_process',side_effect=read):
                    result=owner.observe_compiler(rows[0],'/tools/Editor','/tools/zig',
                         'a'*64 if mode=='source' else hashlib.sha256(b'new').hexdigest())
                self.assertIsNone(result)

    def test_process_inventory_bound_is_explicit(self):
        with patch.object(owner.Path,'glob',return_value=[Path('/proc/1')]*(owner.MAX_PROCESSES+1)):
            with self.assertRaises(ValueError):owner.observe_compiler(chain()[0],'/tools/Editor','/tools/zig','a'*64)

    def test_complete_native_close_receipt(self):
        owner.verify_close_receipt(receipt())

    def test_stop_late_admission_failed_exit_and_partial_receipts_reject(self):
        changes=[lambda v:v.update(actions=['launch-play','F5','WM_DELETE_WINDOW']),
                 lambda v:v.update(exit_reason='application-close'),lambda v:v.update(editor_exit=1),
                 lambda v:v.update(compiler_live_after_editor_exit=True),
                 lambda v:v.update(admissions_after_close=[['1','1'],['1','2']]),
                 lambda v:v.update(late_generation_dispatched=True),lambda v:v.update(passed=False),
                 lambda v:v.update(schema=True),lambda v:v.update(cleanup_errors=['failed']),
                 lambda v:v.update(failure={}),lambda v:v['initial_live'].update(ticks=0),
                 lambda v:v['initial_live'].update(generation=True),lambda v:v.pop('compiler')]
        for i,change in enumerate(changes):
            value=receipt();change(value)
            with self.subTest(i=i),self.assertRaises(ValueError):owner.verify_close_receipt(value)

    def test_stale_or_backwards_clock_and_slow_close_reject(self):
        for close,exited in [(1,2_000_000_000),(1_500_000_001,2_000_000_000),
                             (1_000_010_000,1),(1_000_010_000,17_000_010_001)]:
            value=receipt();value.update(close_requested_monotonic_ns=close,editor_exited_monotonic_ns=exited)
            with self.subTest(close=close,exited=exited),self.assertRaises(ValueError):owner.verify_close_receipt(value)

    def test_missing_changed_or_foreign_authored_and_compiler_hashes_reject(self):
        changes=[lambda v:v['authored_after_close'].update(**{'Main.scene':'d'*64}),
                 lambda v:v['authored_expected'].pop('Main.scene'),
                 lambda v:v['authored_before_edit'].update(**{'Scripts/game.zig':'b'*64}),
                 lambda v:v['compiler'].update(compiled_script_sha256='d'*64),
                 lambda v:v['compiler'].pop('chain')]
        for i,change in enumerate(changes):
            value=receipt();change(value)
            with self.subTest(i=i),self.assertRaises(ValueError):owner.verify_close_receipt(value)


if __name__ == '__main__':
    unittest.main()
