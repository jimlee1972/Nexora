"""Check publication ordering and update disposable local clones without calling GitHub."""
import zipfile
import io
import json
from pathlib import Path, PureWindowsPath
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import PublishLocal as local
import VerifyConsumer as consumer
import UpdateMain as checkout


class PublishTests(unittest.TestCase):
    def setUp(self):
        quiet = patch('builtins.print')
        quiet.start()
        self.addCleanup(quiet.stop)

    source = 'a' * 40
    version = '0.3.1'
    tag = 'sdk-2d-windows-x64-v0.3.1'

    def test_consumer_windows_environment(self):
        for root_key in ('SYSTEMROOT', 'SystemRoot', 'windir'):
            env = {root_key: 'D:/Windows', 'Path': 'unwanted', 'Gh_Token': 'fixture',
                   'WindowsSdkDir': 'sdk', 'Include': 'compiler', 'ZIG_LIB_DIR': 'old',
                   'CMake_Toolchain_File': 'old', 'PYTHONPATH': 'old', 'NEXORA_PLAYER_TEXTURE_DIR': 'old'}
            with self.subTest(key=root_key), patch.object(local.os, 'environ', env), \
                    patch.object(local.shutil, 'which', return_value='tools/cmake.exe'):
                child = local.consumer_env(Path('zig/zig.exe'), Path('temp'))
                self.assertEqual(child['SYSTEMROOT'], 'D:/Windows')
                self.assertIn(str(Path('D:/Windows/System32')), child['PATH'])
                self.assertNotIn('unwanted', child['PATH'])
                self.assertFalse({'GH_TOKEN', 'WINDOWSSDKDIR', 'INCLUDE', 'ZIG_LIB_DIR'} & child.keys())
                self.assertFalse({'CMAKE_TOOLCHAIN_FILE','PYTHONPATH','NEXORA_PLAYER_TEXTURE_DIR'} & child.keys())
                self.assertEqual(child['PYTHONUTF8'], '1')
                self.assertEqual(child['TEMP'], 'temp')
                self.assertEqual(env['Path'], 'unwanted')

    def test_missing_windows_directory_blocks_build(self):
        with patch.object(local.os, 'environ', {}), patch.object(local.shutil, 'which', return_value='tool'), \
                patch.object(local.BuildLocal, 'build') as build, patch.object(local, 'publish') as publish:
            with self.assertRaisesRegex(ValueError, 'SystemRoot.*WINDIR'):
                local.main(io.StringIO())
            build.assert_not_called()
            publish.assert_not_called()

    def test_cmd_launchers_keep_unicode_messages_in_python(self):
        for name in ('BuildNexoraSDK.cmd', 'PublishNexoraSDK.cmd'):
            script = (Path(__file__).resolve().parents[3] / name).read_bytes()
            self.assertTrue(script.isascii(), name)
            self.assertNotIn(b'\\xef\\xbb\\xbf', script)
            self.assertIn(b'-X utf8', script)

    def test_dirty_checkout_is_not_staged(self):
        with patch.object(checkout, 'command', side_effect=['https://github.com/' + local.REPO] * 2 +
                          ['?? secret.txt']) as git:
            with self.assertRaisesRegex(ValueError, 'secret.txt'):
                local.source_commit()
            self.assertEqual(git.call_count, 3)

    def test_source_changed_before_push(self):
        with patch.object(local, 'source_commit', return_value='b' * 40), \
                patch.object(local, 'command') as command:
            with self.assertRaises(ValueError):
                local.preflight(self.source, self.tag)
            command.assert_not_called()

    def test_validation_failure_blocks_push(self):
        with patch.object(local, 'source_commit', return_value=self.source), \
                patch.object(local, 'preflight'), patch.object(local, 'zig_executable'), \
                patch.object(local, 'command', return_value='true'), \
                patch.object(local.shutil, 'which', return_value='fixture'), \
                patch.object(local.NextVersion, 'released_version', return_value=self.version), \
                patch.object(local.BuildLocal, 'run'), patch.object(local.BuildLocal, 'build'), \
                patch.object(local, 'validate', side_effect=ValueError('consumer')), \
                patch.object(local, 'publish') as publish, patch.dict(local.os.environ, SYSTEMROOT='C:/Windows'):
            with self.assertRaisesRegex(ValueError, 'consumer'):
                local.main(io.StringIO())
            publish.assert_not_called()

    def test_windows_tool_paths(self):
        root = PureWindowsPath('G:/proj/SDK 陰陽')
        args = consumer.configure_command(root/'cmake.exe', root/'src', root/'build', root, root/'zig.exe')
        self.assertIn('-DZIG_EXECUTABLE:FILEPATH=G:/proj/SDK 陰陽/zig.exe', args)
        self.assertIn('-DCMAKE_MAKE_PROGRAM:FILEPATH=G:/proj/SDK 陰陽/Tools/Ninja/ninja.exe', args)
        with patch.object(consumer.shutil, 'which', return_value=None):
            with self.assertRaisesRegex(ValueError, 'cmake'):
                consumer.resolve_tool('cmake')

    def test_local_consumer_receipt(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            archive = root / f'Nexora-2D-SDK-Windows-x64-{self.version}.zip'
            manifest = json.dumps(dict(source_commit=self.source, version=self.version, files={}))
            (root/'sdk.json').write_text(manifest)
            with zipfile.ZipFile(archive, 'w') as z:
                z.writestr('sdk.json', manifest)
            checksum = archive.with_suffix('.zip.sha256')
            digest = local.file_digest(archive)
            zig = root/'zig.exe'

            def simulate(args, env, log):
                self.assertEqual(args[args.index('--zig')+1], zig)
                self.assertTrue((args[args.index('--sdk')+1]/'sdk.json').is_file())
                evidence = args[args.index('--output')+1]
                evidence.mkdir()
                receipt = dict(status='PASS', version=self.version, source_commit=self.source,
                               archive_sha256=digest, real_zig_hd2d=True, offline_rebuild=True,
                               native_dx12='PASS', two_processes=True, canonical_atlas_clip=True,
                               hd2d_reload_cycles=2, gamepad_device_notifications=True,
                               authored_scene_headless=True, authored_scene_dx12=True)
                (evidence/'acceptance.json').write_text(json.dumps(receipt))

            with patch.object(local, 'BUILD', root), patch.object(local, 'consumer_env', return_value={}), \
                    patch.object(local.BuildLocal, 'run', side_effect=simulate) as run:
                args = (root, self.version, self.source, self.tag, zig, io.StringIO())
                checksum.write_bytes(b'wrong')
                with self.assertRaisesRegex(ValueError, 'ZIP'):
                    local.validate(*args)
                run.assert_not_called()
                checksum.write_bytes((digest+'  '+archive.name+'\r\n').encode())
                assets = local.validate(*args)
                self.assertEqual(len(assets), 4)
                self.assertEqual(assets[archive], digest)

    def test_promotion(self):
        for case in ('ok', 'delay', 'collision', 'modified', 'digest', 'missing', 'public',
                     'new_head', 'new_tag', 'new_version', 'bad_response'):
            with self.subTest(case=case), tempfile.TemporaryDirectory() as temp:
                calls = []
                assets = {}
                for name in ('sdk.zip', 'sdk.zip.sha256', 'sdk.json', 'validation.txt'):
                    path = Path(temp)/name
                    path.write_bytes(name.encode())
                    assets[path] = local.file_digest(path)
                if case == 'modified':
                    path.write_bytes(b'changed')
                uploaded = [dict(name=p.name, state='uploaded', digest='sha256:'+h) for p,h in assets.items()]
                if case == 'digest':
                    uploaded[0]['digest'] = 'sha256:wrong'
                if case == 'missing':
                    uploaded.pop()

                def command(*args, **kwargs):
                    calls.append(args)
                    if args[:2] == ('git', 'ls-remote'):
                        main = tag = self.source
                        if calls.count(args) == 2:
                            if case == 'new_head':
                                main = 'b'*40
                            if case == 'new_tag':
                                tag = 'c'*40
                        return main+'\trefs/heads/main\n'+tag+'\trefs/tags/'+self.tag
                    if '--paginate' in args:
                        if case == 'delay' and calls.count(args) == 1:
                            return ''
                        return json.dumps(dict(id=321, draft=case != 'public', assets=uploaded))
                    if 'PATCH' in args:
                        self.assertIn('repos/'+local.REPO+'/releases/321', args)
                        self.assertIn('draft=false', args)
                        return json.dumps(dict(id=321, draft=case == 'bad_response', prerelease=False,
                                               tag_name=self.tag, assets=uploaded, html_url='published'))
                    self.assertIn(args[:2], [('git', 'push'), ('gh', 'release')])

                versions = ['other' if case == 'collision' else self.version,
                            'other' if case == 'new_version' else self.version]
                with patch.object(local, 'command', side_effect=command), patch.object(local, 'preflight'), \
                        patch.object(local.NextVersion, 'released_version', side_effect=versions), \
                        patch.object(local.time, 'sleep'):
                    args = (self.source, self.version, self.tag, assets)
                    if case in ('ok', 'delay'):
                        self.assertEqual(local.publish(*args), 'published')
                        self.assertEqual(calls[0], ('git', 'push', '--atomic', '--no-follow-tags', 'origin',
                                         self.source + ':refs/heads/main', self.source + ':refs/tags/' + self.tag))
                        self.assertIn('--draft', calls[2])
                    else:
                        with self.assertRaises(ValueError):
                            local.publish(*args)
                        if case in ('collision', 'modified'):
                            self.assertEqual(calls, [])
                    self.assertEqual(sum('PATCH' in call for call in calls), int(case in ('ok','delay','bad_response')))


class MainUpdateTests(unittest.TestCase):
    """Use disposable local Git repositories. Never run a producer or contact GitHub."""

    def setUp(self):
        import subprocess
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.remote = root / 'remote'
        self.checkout = root / 'Nexora local'
        self.git = lambda path, *args: subprocess.check_output(
            ['git', '-c', 'user.email=fixture@example.test', '-c', 'user.name=Fixture',
             '-c', 'commit.gpgsign=false', *args], cwd=path, encoding='utf-8').strip()
        self.git(root, 'init', '-q', '-b', 'main', self.remote)
        self.initial = self.commit(self.remote, 'initial')
        self.git(root, 'clone', '-q', self.remote, self.checkout)
        real = local.command

        def fixture_command(*args, **kwargs):
            # Substitute only the identity check. All fetch/merge operations stay local.
            if args[:3] == ('git', 'remote', 'get-url'):
                return 'https://github.com/' + local.REPO + '.git'
            return real(*args, **kwargs)

        for mock in (patch.object(checkout, 'ROOT', self.checkout),
                     patch.object(local, 'ROOT', self.checkout),
                     patch.object(checkout, 'command', side_effect=fixture_command),
                     patch('builtins.print')):
            mock.start()
            self.addCleanup(mock.stop)

    def commit(self, path, value):
        (path / 'source.txt').write_text(value)
        self.git(path, 'add', 'source.txt')
        self.git(path, 'commit', '-qm', value)
        return self.git(path, 'rev-parse', 'HEAD')

    def test_fast_forward_and_repeat(self):
        remote = self.commit(self.remote, 'updated')
        for _ in range(2):
            checkout.update_main(io.StringIO())
            self.assertEqual(local.source_commit(), remote)
            self.assertEqual((self.checkout / 'source.txt').read_text(), 'updated')

    def test_preserve_local_commits_and_stop_on_divergence(self):
        head = self.commit(self.checkout, 'local')
        checkout.update_main(io.StringIO())
        self.assertEqual(local.source_commit(), head)
        self.commit(self.remote, 'remote')
        with self.assertRaisesRegex(ValueError, '各有新提交'):
            checkout.update_main(io.StringIO())
        self.assertEqual(local.source_commit(), head)

    def test_other_branch_and_dirty_checkout(self):
        self.commit(self.remote, 'updated')
        self.git(self.checkout, 'switch', '-qc', 'feature')
        with self.assertRaisesRegex(ValueError, 'main'):
            checkout.update_main(io.StringIO())
        self.git(self.checkout, 'switch', '-q', 'main')
        source = self.checkout / 'source.txt'
        source.write_text('unfinished')
        with self.assertRaisesRegex(ValueError, 'source.txt'):
            checkout.update_main(io.StringIO())
        self.assertEqual(source.read_text(), 'unfinished')
        self.assertEqual(self.git(self.checkout, 'rev-parse', 'HEAD'), self.initial)

    def test_remote_advanced_during_validation(self):
        self.commit(self.remote, 'after validation')
        with self.assertRaisesRegex(ValueError, '重新執行'):
            local.preflight(self.initial, 'fixture')
        self.assertEqual(local.source_commit(), self.initial)

    def test_build_launcher_updates_before_build_without_publishing(self):
        script = (Path(__file__).resolve().parents[3] / 'BuildNexoraSDK.cmd').read_text(encoding='utf-8')
        tail = script.split('setlocal EnableDelayedExpansion', 1)[1]
        update = tail.index(r'"Tools\SDK\UpdateMain.py"')
        status = tail.index('set "RESULT=!ERRORLEVEL!"', update)
        gate = tail.index('if "!RESULT!"=="0" (', status)
        self.assertGreater(tail.index(r'"Tools\SDK\BuildLocal.py"'), gate)
        self.assertNotIn('PublishLocal.py', script)
        self.assertIs(local.update_main, checkout.update_main)

    def test_managed_shallow_checkout_updates(self):
        self.checkout = self.checkout.parent / 'Nexora-local'
        self.git(self.checkout.parent, 'clone', '-q', '--depth', '1', '--single-branch',
                 '--branch', 'main', self.remote.as_uri(), self.checkout)
        remote = self.commit(self.remote, 'new main')
        with patch.object(checkout, 'ROOT', self.checkout):
            checkout.update_main(io.StringIO())
            self.assertEqual(checkout.source_commit(), remote)
