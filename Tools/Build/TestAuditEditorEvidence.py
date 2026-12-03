"""Static log/identity tests only: no GitHub calls, configure, build or native execution."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from AuditEditorEvidence import audit, parse_log, safe_error, validate_identity


def row(position, total, identity, name, status='Passed'):
    return f'2026-12-03T03:00:00Z {position}/{total} Test #{identity}: {name} ...{status} 0.01 sec'


class EvidenceTests(unittest.TestCase):
    def test_raw_download_preserves_control_bytes_and_native_results(self):
        source = 'a' * 40
        run = dict(id=3, head_sha=source, repository=dict(full_name='jimlee1972/Nexora'),
                   conclusion='failure')
        job = dict(run_id=3, head_sha=source, status='completed', name='original',
                   conclusion='failure')
        raw = ('2026-12-03T03:00:00Z \x1b]0;fixture-title\x07\n' +
               row(1, 3, 1, 'editor.linux_twod_asset_controls').replace('Z ', 'Z \x1b[31m', 1) +
               '\x1b[0m\n' +
               row(2, 3, 2, 'font', '***Skipped') + '\n' +
               row(3, 3, 3, 'original.failure', '***Failed') + '\n').encode()
        for requires_opt_in in (False, True):
            with self.subTest(requires_opt_in=requires_opt_in), tempfile.TemporaryDirectory() as tmp:
                output = Path(tmp) / 'audit'
                console = io.StringIO()

                def download(command, **kwargs):
                    self.assertEqual(command[:3], ['gh', 'api',
                        'repos/jimlee1972/Nexora/actions/jobs/7/logs'])
                    if not requires_opt_in:
                        self.assertNotIn('--allow-escape-sequences', command)
                    elif '--allow-escape-sequences' not in command:
                        kwargs['stdout'].write(b'partial rejected download')
                        return subprocess.CompletedProcess(command, 1, stderr=(
                            b'the response contains terminal escape sequences; '
                            b'pass --allow-escape-sequences to output it anyway\n'))
                    kwargs['stdout'].write(raw)
                    return subprocess.CompletedProcess(command, 0, stderr=b'')

                with patch('AuditEditorEvidence.api', side_effect=[run, job]), \
                     patch('AuditEditorEvidence.subprocess.run', side_effect=download), \
                     contextlib.redirect_stdout(console):
                    audit('jimlee1972/Nexora', 3, source, [7], output)
                self.assertEqual((output / 'job-7.log').read_bytes(), raw)
                self.assertFalse((output / 'job-7.log.part').exists())
                summary = json.loads((output / 'summary.json').read_text())
                self.assertFalse(summary['native_tests_executed'])
                self.assertEqual(summary['original_run_conclusion'], 'failure')
                report = summary['jobs'][0]
                self.assertEqual(report['original_job_conclusion'], 'failure')
                self.assertEqual(report['log_sha256'], hashlib.sha256(raw).hexdigest())
                self.assertTrue(report['largest_registry_complete'])
                self.assertEqual(report['largest_registry_counts'],
                                 dict(passed=1, skipped=1, failed=1, not_run=0))
                errors = json.loads((output / 'job-7-download.json').read_text())
                self.assertEqual(len(errors), int(requires_opt_in))
                self.assertEqual(report['download_errors'], errors)
                self.assertNotIn('\x1b', console.getvalue())
                self.assertNotIn('\x07', console.getvalue())

    def test_unrelated_download_failures_never_enable_escape_opt_in(self):
        source = 'a' * 40
        run = dict(id=3, head_sha=source, repository=dict(full_name='jimlee1972/Nexora'),
                   conclusion=None)
        job = dict(run_id=3, head_sha=source, status='completed', name='original',
                   conclusion='success')
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / 'audit'
            console = io.StringIO()
            with patch('AuditEditorEvidence.api', side_effect=[run, job]), \
                 patch('AuditEditorEvidence.subprocess.run', return_value=subprocess.CompletedProcess(
                     [], 1, stderr=b'HTTP 401 authentication failed')) as download, \
                 contextlib.redirect_stdout(console):
                with self.assertRaisesRegex(ValueError, 'original log download failed'):
                    audit('jimlee1972/Nexora', 3, source, [7], output)
            self.assertEqual(download.call_count, 2)
            self.assertTrue(all('--allow-escape-sequences' not in call.args[0]
                                for call in download.call_args_list))
            self.assertFalse((output / 'job-7.log').exists())
            self.assertFalse((output / 'summary.json').exists())
            self.assertEqual(len(json.loads((output / 'job-7-download.json').read_text())), 2)

    def test_standard_cli_prefixes(self):
        result = parse_log('job\tstep\t' + row(1, 1, 7, 'real'))
        self.assertTrue(result['largest_registry_complete'])
        self.assertEqual(result['largest_registry_counts']['passed'], 1)

    def test_diagnostics_redact_tokens_and_signed_urls(self):
        with patch.dict('os.environ', {'GH_TOKEN':'private-test-token'}):
            message = safe_error(b'private-test-token GET https://example.test/log?sig=secret Forbidden')
        self.assertNotIn('private-test-token', message)
        self.assertNotIn('sig=secret', message)
        self.assertIn('Forbidden', message)

    def test_full_registry_separate_from_smaller_preflight(self):
        result = parse_log('\n'.join([row(1, 1, 1, 'preflight'),
            row(1, 2, 1, 'first'), row(2, 2, 2, 'second')]))
        self.assertTrue(result['largest_registry_complete'])
        self.assertEqual(result['largest_registry_counts']['passed'], 2)
        self.assertEqual(len(result['events']), 3)

    def test_skip_and_not_run_are_never_passes(self):
        result = parse_log('\n'.join([row(1, 3, 1, 'first'),
            row(2, 3, 2, 'font', '***Skipped'), row(3, 3, 3, 'missing', '***Not Run')]))
        self.assertEqual(result['largest_registry_counts'],
                         dict(passed=1, skipped=1, failed=0, not_run=1))

    def test_timeout_and_failure_context_retained(self):
        result = parse_log('RuntimeError: original deadline\n' +
                          row(1, 1, 1, 'editor.linux_packaged_source_reload', '***Timeout'))
        self.assertEqual(result['failed'][0]['status'], 'failed')
        self.assertIn('RuntimeError: original deadline', result['failure_contexts'][0]['lines'])
        self.assertEqual(result['workflow_cases'][0]['status'], 'failed')

    def test_duplicate_or_incomplete_registry_is_not_complete(self):
        for text in [row(1, 2, 1, 'first'),
                     '\n'.join([row(1, 2, 1, 'first'), row(1, 2, 1, 'first')])]:
            self.assertFalse(parse_log(text)['largest_registry_complete'])

    def test_nested_output_does_not_forge_registry(self):
        nested = row(1, 999, 1, 'nested').replace('Z ', 'Z 5: ', 1)
        result = parse_log(nested + '\n' + row(1, 1, 7, 'real'))
        self.assertEqual(result['largest_registry'], 1)
        self.assertTrue(result['largest_registry_complete'])

    def test_identity_rejects_foreign_source_repository_and_incomplete_job(self):
        source = 'a' * 40
        run = dict(id=3, head_sha=source, repository=dict(full_name='jimlee1972/Nexora'))
        job = dict(run_id=3, head_sha=source, status='completed')
        validate_identity(run, job, 'jimlee1972/Nexora', source, 3)
        for key, value in [('head_sha', 'b' * 40), ('run_id', 4), ('status', 'in_progress')]:
            with self.assertRaises(ValueError):
                validate_identity(run, dict(job, **{key:value}), 'jimlee1972/Nexora', source, 3)
        with self.assertRaises(ValueError):
            validate_identity(dict(run, repository=dict(full_name='other/repo')),
                              job, 'jimlee1972/Nexora', source, 3)


if __name__ == '__main__':
    unittest.main()
