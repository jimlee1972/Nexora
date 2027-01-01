"""Exercise publication ordering without building, changing refs or calling GitHub."""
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


class PublishTests(unittest.TestCase):
    def setUp(self):
        quiet = patch('builtins.print')
        quiet.start()
        self.addCleanup(quiet.stop)

    source = 'a' * 40
    version = '0.3.1'
    tag = 'sdk-2d-windows-x64-v0.3.1'

    def test_dirty_checkout_is_not_staged(self):
        with patch.object(local, 'command', side_effect=['https://github.com/' + local.REPO] * 2 +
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
                patch.object(local, 'publish') as publish, patch.dict(local.os.environ):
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
