import sys
import unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from NextVersion import PREFIX, next_version, released_version


class VersionTests(unittest.TestCase):
    def test_baseline(self):
        self.assertEqual(next_version([]), '0.3.1')
        self.assertEqual(next_version([PREFIX + '0.3.0']), '0.3.1')

    def test_numeric_max_and_unrelated_tags(self):
        tags = ['v2.0.1', 'editor-v1.0.0', PREFIX + '1.0.0-rc1', PREFIX + '0.3.10', PREFIX + '0.3.9']
        self.assertEqual(next_version(tags), '0.3.11')
        self.assertEqual(next_version(tags + [PREFIX + '1.2.8']), '1.2.9')

    def test_read_only_retries(self):
        with patch('NextVersion.subprocess.check_output', return_value=PREFIX + '0.3.1\n') as api:
            self.assertEqual(released_version(), '0.3.2')
            self.assertEqual(released_version(), '0.3.2')
            self.assertIn('--paginate', api.call_args.args[0])
            self.assertIn('.draft == false and .prerelease == false', api.call_args.args[0][-1])
