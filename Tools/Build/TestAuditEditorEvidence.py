"""Static log/identity tests only: no GitHub calls, configure, build or native execution."""
import unittest
from unittest.mock import patch
from AuditEditorEvidence import parse_log, safe_error, validate_identity


def row(position, total, identity, name, status='Passed'):
    return f'2026-12-03T03:00:00Z {position}/{total} Test #{identity}: {name} ...{status} 0.01 sec'


class EvidenceTests(unittest.TestCase):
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
