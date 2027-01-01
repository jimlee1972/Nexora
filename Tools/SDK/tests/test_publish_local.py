"""Check publication ordering and update disposable local clones without calling GitHub."""
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import PublishLocal as local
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
                   'WindowsSdkDir': 'sdk', 'Include': 'compiler', 'ZIG_LIB_DIR': 'old'}
            with self.subTest(key=root_key), patch.object(local.os, 'environ', env), \
                    patch.object(local.shutil, 'which', return_value='tools/cmake.exe'):
                child = local.consumer_env(Path('zig/zig.exe'), Path('temp'))
                self.assertEqual(child['SYSTEMROOT'], 'D:/Windows')
                self.assertIn(str(Path('D:/Windows/System32')), child['PATH'])
                self.assertNotIn('unwanted', child['PATH'])
                self.assertFalse({'GH_TOKEN', 'WINDOWSSDKDIR', 'INCLUDE', 'ZIG_LIB_DIR'} & child.keys())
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

    def test_promotion(self):
        with tempfile.TemporaryDirectory() as temp:
            asset = Path(temp) / 'example.zip'
            asset.write_bytes(b'candidate')
            for case in ('ok', 'collision', 'digest', 'new_head'):
                calls = []

                def command(*args, **kwargs):
                    calls.append(args)
                    if args[:2] == ('gh', 'api'):
                        digest = hashlib.sha256(asset.read_bytes()).hexdigest()
                        return json.dumps(dict(draft=True, assets=[dict(
                            name=asset.name, state='uploaded',
                            digest='sha256:' + (digest if case != 'digest' else '0' * 64))]))
                    if args[:2] == ('git', 'ls-remote'):
                        return ('b' * 40 if case == 'new_head' else self.source) + '\trefs/heads/main'

                with self.subTest(case=case), patch.object(local, 'preflight'), \
                        patch.object(local, 'command', side_effect=command), \
                        patch.object(local.NextVersion, 'released_version',
                                     return_value='0.3.2' if case == 'collision' else self.version):
                    if case == 'ok':
                        local.publish(self.source, self.version, self.tag, [asset])
                        self.assertEqual(calls[0], ('git', 'push', '--atomic', 'origin',
                                         self.source + ':refs/heads/main', self.source + ':refs/tags/' + self.tag))
                        self.assertIn('--draft', calls[1])
                        self.assertIn('--draft=false', calls[-1])
                    else:
                        with self.assertRaises(ValueError):
                            local.publish(self.source, self.version, self.tag, [asset])
                        self.assertFalse(any('--draft=false' in call for call in calls))
                        if case == 'collision':
                            self.assertEqual(calls, [])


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
