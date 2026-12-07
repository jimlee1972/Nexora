"""Static CI policy checks; never configure, compile or dispatch Actions."""
from pathlib import Path
import os
import subprocess
import sys
import unittest

import yaml


ROOT = Path(__file__).resolve().parents[2]


def workflow(name):
    return yaml.load((ROOT / '.github/workflows' / name).read_text(), Loader=yaml.BaseLoader)


class WorkflowSeparationTests(unittest.TestCase):
    def test_only_compile_entry_has_automatic_triggers(self):
        for path in (ROOT / '.github/workflows').glob('*.yml'):
            triggers = set(workflow(path.name)['on'])
            if path.name == 'pr-compile.yml':
                self.assertEqual(triggers, {'pull_request', 'workflow_dispatch'})
                self.assertEqual(workflow(path.name)['on']['pull_request']['branches'], ['main'])
            else:
                self.assertFalse(triggers - {'workflow_dispatch', 'workflow_call'}, path.name)

    def test_pr_builds_all_desktop_profiles_without_tests_or_packaging(self):
        pr = workflow('pr-compile.yml')
        self.assertEqual(pr['permissions'], {'contents': 'read'})
        self.assertEqual(set(pr['jobs']), {'compile', 'compile-result'})
        compile_job = pr['jobs']['compile']
        self.assertNotIn('if', compile_job)
        self.assertNotIn('uses', compile_job)
        self.assertEqual({row['preset'] for row in compile_job['strategy']['matrix']['include']},
                         {'linux-development', 'windows-development', 'macos-development'})
        steps = compile_job['steps']
        checkout = next(step for step in steps if step.get('uses', '').startswith('actions/checkout@'))
        self.assertEqual(checkout['with'], {'persist-credentials': 'false'})
        commands = '\n'.join(step.get('run', '') for step in steps)
        self.assertIn('-DBUILD_TESTING=OFF', commands)
        self.assertIn('-DNEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL=ON', commands)
        self.assertIn('-DNEXORA_ENABLE_PROJECT_PLAYER_NATIVE=ON', commands)
        self.assertIn('cmake --build --preset ${{ matrix.preset }}', commands)
        for forbidden in ('ctest', 'pytest', 'unittest', 'zig test', 'Tools/Package/',
                          'Tools/Hardening/', 'gh workflow', '--target', 'Evidence'):
            self.assertNotIn(forbidden, commands)
        self.assertFalse(any('upload-artifact' in step.get('uses', '') for step in steps))

    def test_compile_aggregate_rejects_failure_cancellation_and_skip(self):
        gate = workflow('pr-compile.yml')['jobs']['compile-result']
        self.assertEqual(gate['if'], 'always()')
        self.assertEqual(gate['needs'], 'compile')
        script = gate['steps'][0]['run'].split("python3 - <<'PYTHON'\n", 1)[1].rsplit('PYTHON', 1)[0]
        for result in ('success', 'failure', 'cancelled', 'skipped', ''):
            run = subprocess.run([sys.executable, '-c', script],
                                 env=dict(os.environ, COMPILE_RESULT=result), capture_output=True)
            self.assertEqual(run.returncode == 0, result == 'success', result)

    def test_full_validation_retains_independent_manual_producer(self):
        full = workflow('build.yml')
        self.assertEqual(full['name'], 'Full Validation')
        self.assertEqual(set(full['on']), {'workflow_dispatch'})
        self.assertIn('ci-result', full['jobs'])
        desktop = '\n'.join(step.get('run', '') for step in full['jobs']['desktop']['steps'])
        self.assertIn('ctest --preset', desktop)
        self.assertIn('NexoraShowcasePackageDevelopmentEvidence', desktop)
        self.assertIn('build-contract', full['jobs'])
        self.assertIn('editor-linux-display', full['jobs'])
        self.assertIn('cloud-priorities-candidate', full['jobs'])
        # Publication still requires the manual full producer, never the PR compilation run.
        for name in ('release.yml', 'editor-release.yml', 'windows-2d-sdk-release.yml'):
            text = (ROOT / '.github/workflows' / name).read_text()
            self.assertIn('build.yml', text)
            self.assertIn('event=workflow_dispatch', text)
            self.assertNotIn('pr-compile.yml', text)


if __name__ == '__main__':
    unittest.main()
