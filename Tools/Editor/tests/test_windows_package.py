"""Synthetic dependency admission tests; these do not execute Windows binaries."""
import sys
import struct
from pathlib import Path
import tempfile
import unittest
import json
import subprocess
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from PackageWindowsEditor import (dependency_closure, relocated_environment, stage_game_build_runtime,
                                  require_gui_subsystem, require_package_inventory, digest,
                                  require_game_zig, verify_script_reload)


class Dependencies(unittest.TestCase):
    def test_reload_receipt_rejects_partial_cycles_reset_state_and_live_children(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            evidence = root / 'reload'
            evidence.mkdir()
            receipt = {'status': 'PASS', 'cycles': 32, 'full_32_cycle_gate': True,
                       'actual_ctrl_p': True, 'preserved_mtime_edits': True,
                       'stop_cancelled_real_compilation': True, 'exit': 0,
                       'remaining_owned_job_processes': 0,
                       'observed_children_terminated': [{'pid': 123, 'name': 'cmake.exe'}],
                       'active_generation_before_faults': 33,
                       'faults': [{'kind': kind, 'generation': 33, 'rejected': True,
                                   'old_dispatch_continued': True, 'diagnostic': 'expected failure',
                                   'counter': 3300 + i * 100, 'scene': 1, 'entity': 4}
                                  for i, kind in enumerate(('compile', 'restore', 'initialize', 'start'))],
                       'recovery': {'version': 40, 'counter': 3700, 'scene': 1, 'entity': 4,
                                    'committed': True},
                       'sequence': [{'version': i, 'counter': i * 100, 'scene': 1, 'entity': 4}
                                    for i in range(33)]}
            result = subprocess.CompletedProcess([], 0, b'native stdout', b'native stderr')
            with patch('PackageWindowsEditor.subprocess.run', return_value=result):
                (evidence / 'receipt.json').write_text(json.dumps(receipt))
                verify_script_reload(root / 'NexoraEditor.exe', evidence, 32)
                self.assertEqual((root / 'script-reload.stdout.log').read_bytes(), b'native stdout')
                sequence = receipt['sequence']
                receipt['sequence'] = sequence[:12]
                (evidence / 'receipt.json').write_text(json.dumps(receipt))
                with self.assertRaisesRegex(RuntimeError, 'incomplete'):
                    verify_script_reload(root / 'NexoraEditor.exe', evidence, 32)
                receipt['sequence'] = sequence
                receipt['remaining_owned_job_processes'] = 0
                faults = receipt['faults']
                receipt['faults'] = []
                (evidence / 'receipt.json').write_text(json.dumps(receipt))
                with self.assertRaisesRegex(RuntimeError, 'failure/recovery.*incomplete'):
                    verify_script_reload(root / 'NexoraEditor.exe', evidence, 32)
                receipt['faults'] = faults
                for key, broken, original in [('counter', 0, 3400), ('generation', 34, 33),
                                               ('entity', 9, 4)]:
                    faults[1][key] = broken
                    (evidence / 'receipt.json').write_text(json.dumps(receipt))
                    with self.assertRaisesRegex(RuntimeError, 'rejected candidates changed'):
                        verify_script_reload(root / 'NexoraEditor.exe', evidence, 32)
                    faults[1][key] = original
                receipt['sequence'] = sequence
                sequence[16]['counter'] = 0
                (evidence / 'receipt.json').write_text(json.dumps(receipt))
                with self.assertRaisesRegex(RuntimeError, 'state/handles'):
                    verify_script_reload(root / 'NexoraEditor.exe', evidence, 32)
                sequence[16]['counter'] = 1600
                receipt['remaining_owned_job_processes'] = 1
                (evidence / 'receipt.json').write_text(json.dumps(receipt))
                with self.assertRaisesRegex(RuntimeError, 'incomplete'):
                    verify_script_reload(root / 'NexoraEditor.exe', evidence, 32)

    def test_reload_failure_and_timeout_preserve_output_and_cannot_admit(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            evidence = root / 'reload'
            with patch('PackageWindowsEditor.subprocess.run', return_value=
                       subprocess.CompletedProcess([], 1, b'failed stdout', b'failed stderr')):
                with self.assertRaisesRegex(RuntimeError, 'failed'):
                    verify_script_reload(root / 'NexoraEditor.exe', evidence, 32)
            self.assertEqual((root / 'script-reload.stderr.log').read_bytes(), b'failed stderr')
            with patch('PackageWindowsEditor.subprocess.run', side_effect=
                       subprocess.TimeoutExpired([], 4200, output=b'partial stdout', stderr=b'partial stderr')):
                with self.assertRaisesRegex(RuntimeError, 'timed out'):
                    verify_script_reload(root / 'NexoraEditor.exe', evidence, 32)
            self.assertEqual((root / 'script-reload.stdout.log').read_bytes(), b'partial stdout')
            self.assertEqual((root / 'script-reload.stderr.log').read_bytes(), b'partial stderr')

    def test_actual_archive_inventory_rejects_tamper_and_extra_public_apps(self):
        with tempfile.TemporaryDirectory() as temporary:
            package = Path(temporary)
            editor = package / 'NexoraEditor.exe'
            editor.write_bytes(b'editor')
            inventory = package / 'inventory.json'
            inventory.write_text(json.dumps({editor.name: digest(editor)}))
            require_package_inventory(package)
            editor.write_bytes(b'tampered')
            with self.assertRaisesRegex(RuntimeError, 'inventory mismatch'):
                require_package_inventory(package)
            extra = package / 'Extra.exe'
            extra.write_bytes(b'extra')
            inventory.write_text(json.dumps({p.name: digest(p) for p in (editor, extra)}))
            with self.assertRaisesRegex(RuntimeError, 'public root executable'):
                require_package_inventory(package)

    def test_editor_requires_gui_pe_subsystem(self):
        with tempfile.TemporaryDirectory() as temporary:
            executable = Path(temporary) / 'Editor.exe'
            for magic in (0x10b, 0x20b):
                data = bytearray(128 + 24 + 240)
                data[:2] = b'MZ'
                struct.pack_into('<I', data, 60, 128)
                data[128:132] = b'PE\0\0'
                struct.pack_into('<H', data, 148, 240)
                struct.pack_into('<H', data, 152, magic)
                struct.pack_into('<H', data, 220, 2)
                executable.write_bytes(data)
                require_gui_subsystem(executable)
                struct.pack_into('<H', data, 220, 3)
                executable.write_bytes(data)
                with self.assertRaisesRegex(RuntimeError, 'Windows GUI subsystem'):
                    require_gui_subsystem(executable)
            executable.write_bytes(b'not a PE')
            with self.assertRaisesRegex(RuntimeError, 'DOS header'):
                require_gui_subsystem(executable)

    def test_windows_environment_case_and_isolated_path(self):
        for root_key in ('SYSTEMROOT', 'SystemRoot'):
            with self.subTest(root_key=root_key):
                environment = relocated_environment({root_key: r'C:\Windows', 'Path': r'D:\build;C:\OpenSSL'})
                self.assertEqual(environment['PATH'], r'C:\Windows\System32;C:\Windows')
                self.assertNotIn('Path', environment)

    def test_closure_cycles_and_unrelated_tools(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            redist = root / 'redist'
            redist.mkdir()
            for name in ('NexoraEditor.exe', 'NexoraCore.dll', 'Unrelated.exe'):
                (root / name).touch()
            (redist / 'vcruntime140.dll').touch()
            graph = {'NexoraEditor.exe': ['NexoraCore.dll', 'KERNEL32.dll'],
                     'NexoraCore.dll': ['NexoraCore.dll', 'vcruntime140.dll'],
                     'vcruntime140.dll': ['api-ms-win-crt-runtime-l1-1-0.dll']}
            files = dependency_closure(root / 'NexoraEditor.exe', redist, lambda p: graph[p.name])
            self.assertEqual({p.name for p in files}, {'NexoraEditor.exe', 'NexoraCore.dll', 'vcruntime140.dll'})

    def test_explicit_openssl_root_and_its_crt_closure(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            editor = root / 'NexoraEditor.exe'
            editor.touch()
            openssl = root / 'openssl'
            (openssl / 'bin').mkdir(parents=True)
            (openssl / 'bin/libcrypto-3-x64.dll').touch()
            (root / 'vcruntime140.dll').touch()
            graph = {'NexoraEditor.exe': ['libcrypto-3-x64.dll'],
                     'libcrypto-3-x64.dll': ['vcruntime140.dll', 'bcrypt.dll'],
                     'vcruntime140.dll': []}
            files = dependency_closure(editor, root, lambda p: graph[p.name], openssl)
            self.assertIn(openssl / 'bin/libcrypto-3-x64.dll', files)
            with self.assertRaises(RuntimeError):
                dependency_closure(editor, root, lambda p: graph[p.name])

    @patch('PackageWindowsEditor.subprocess.run')
    def test_editor_rejects_other_compilers(self, run):
        for version in ('0.16.0', '0.17.1-dev', ''):
            run.return_value.stdout = version
            with self.assertRaisesRegex(RuntimeError, 'require Zig'):
                require_game_zig(Path('zig.exe'))

    @patch('PackageWindowsEditor.subprocess.run')
    def test_private_game_host_and_tools_relocate_without_development_paths(self, run):
        run.return_value.stdout = "0.17.1\r\n"
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source, package, redist = root / 'source', root / 'package', root / 'redist'
            for directory in (source, package, redist, source / 'cmake/bin',
                              source / 'cmake/share/cmake-test/Modules', source / 'cmake/doc/test',
                              source / 'zig/lib/std'):
                directory.mkdir(parents=True, exist_ok=True)
            for relative in ('Player.exe', 'NexoraCore.dll', 'cmake/bin/cmake.exe',
                             'cmake/share/cmake-test/Modules/resource.cmake',
                             'cmake/doc/test/Copyright.txt', 'ninja.exe', 'ninja-license.txt',
                             'zig/zig.exe', 'zig/LICENSE', 'zig/lib/std/resource.zig'):
                (source / relative).write_text('fixture')
            (source / 'EngineSource.cpp').write_text('must not be packaged')
            (source / 'GameRuntime.profile').write_text('NEXORA_GAME_RUNTIME_1\nplayer=Player.exe\nruntime=' +
                str(source / 'NexoraCore.dll') + '\n')
            result = stage_game_build_runtime(package, source / 'GameRuntime.profile', redist,
                source / 'cmake', source / 'ninja.exe', source / 'zig',
                source / 'ninja-license.txt', lambda _: [])
            profile = (package / 'Runtime/GameRuntime.profile').read_text()
            self.assertEqual(profile, 'NEXORA_GAME_RUNTIME_1\nplayer=Player.exe\nruntime=NexoraCore.dll\n')
            self.assertEqual(result['runtime_files'], 2)
            self.assertEqual(result['zig_version'], '0.17.1')
            self.assertEqual(run.call_args.args[0], [str(package / 'Tools/zig/zig.exe'), 'version'])
            self.assertTrue((package / 'Runtime/Player.exe').is_file())
            self.assertTrue((package / 'Tools/zig/lib/std/resource.zig').is_file())
            self.assertTrue((package / 'licenses/game-build-tools/Zig-MIT.txt').is_file())
            self.assertFalse((package / 'EngineSource.cpp').exists())
            self.assertFalse((package / 'Player.exe').exists())

    def test_unclassified_or_missing_dependency_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            editor = root / 'NexoraEditor.exe'
            editor.touch()
            for dependency in ('foreign.dll', 'NexoraMissing.dll', 'vcruntime140.dll'):
                with self.subTest(dependency=dependency), self.assertRaises(RuntimeError):
                    dependency_closure(editor, root, lambda p: [dependency])


if __name__ == '__main__':
    unittest.main()
