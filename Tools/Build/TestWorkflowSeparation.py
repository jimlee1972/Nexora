"""Static CI policy checks; never configure, compile or dispatch Actions."""
from pathlib import Path
import os
import subprocess
import sys
import unittest

import yaml


ROOT = Path(__file__).resolve().parents[2]


class UniqueKeys(yaml.BaseLoader):
    def construct_mapping(self, node, deep=False):
        result = super().construct_mapping(node, deep)
        if len(result) != len(node.value):
            raise ValueError(f'Duplicate workflow key near {node.start_mark}')
        return result


def workflow(name):
    return yaml.load((ROOT / '.github/workflows' / name).read_text(encoding='utf-8'), Loader=UniqueKeys)


class WorkflowSeparationTests(unittest.TestCase):
    def test_duplicate_job_fields_fail(self):
        with self.assertRaisesRegex(ValueError, 'Duplicate workflow key'):
            yaml.load('jobs: {example: {name: first, name: second}}', Loader=UniqueKeys)

    def test_workflows_are_manual_or_reusable(self):
        for path in (ROOT / '.github/workflows').iterdir():
            if path.suffix in ('.yml', '.yaml'):
                with self.subTest(workflow=path.name):
                    triggers = set(workflow(path.name)['on'])
                    self.assertTrue(triggers)
                    self.assertFalse(triggers - {'workflow_dispatch', 'workflow_call'})

    def test_manual_desktop_compile_omits_tests_and_packaging(self):
        desktop = workflow('desktop-compile.yml')
        self.assertEqual(desktop['name'], '01 建置｜桌面編譯')
        self.assertEqual(set(desktop['on']), {'workflow_dispatch'})
        self.assertEqual(desktop['permissions'], {'contents': 'read'})
        self.assertEqual(set(desktop['jobs']), {'compile', 'compile-result'})
        compile_job = desktop['jobs']['compile']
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
        gate = workflow('desktop-compile.yml')['jobs']['compile-result']
        self.assertEqual(gate['if'], 'always()')
        self.assertEqual(gate['needs'], 'compile')
        script = gate['steps'][0]['run'].split("python3 - <<'PYTHON'\n", 1)[1].rsplit('PYTHON', 1)[0]
        for result in ('success', 'failure', 'cancelled', 'skipped', ''):
            run = subprocess.run([sys.executable, '-c', script],
                                 env=dict(os.environ, COMPILE_RESULT=result), capture_output=True)
            self.assertEqual(run.returncode == 0, result == 'success', result)

    def test_specialists_share_the_cloud_entry(self):
        cloud = workflow('cloud-integration.yml')
        selection = cloud['on']['workflow_dispatch']['inputs']['scope']
        self.assertEqual(selection['default'], '整合驗證')
        self.assertEqual(cloud['on']['workflow_call']['inputs']['scope']['default'], selection['default'])
        self.assertEqual(workflow('build.yml')['jobs']['ci-result']['name'], 'CI result')
        for job, file, option in (
            ('gpu-skinning', 'gpu-skinning.yml', 'GPU 蒙皮'),
            ('native-network', 'native-network.yml', '原生網路'),
            ('cpu-animation-faults', 'cpu-animation-faults.yml', 'CPU 動畫故障復原'),
        ):
            self.assertEqual(set(workflow(file)['on']), {'workflow_call'})
            self.assertEqual(cloud['jobs'][job]['uses'], './.github/workflows/' + file)
            self.assertIn(option, selection['options'])
        self.assertNotIn('native-2d-diagnostics', cloud['jobs'])
        diagnostics = workflow('twod-native-diagnostics.yml')
        self.assertIn('workflow_dispatch', diagnostics['on'])
        self.assertEqual(diagnostics['jobs']['linux-compiler-close']['name'], 'Linux SDK compiler close')
        build = workflow('build.yml')['jobs']
        self.assertNotIn('name', build['desktop'])
        self.assertEqual(build['mimalloc-smoke']['name'], 'mimalloc backend (${{ matrix.preset }})')

    def test_sdk_release_uses_the_current_validated_archive(self):
        full = workflow('build.yml')
        mode = full['on']['workflow_dispatch']['inputs']['sdk_mode']
        self.assertEqual(mode['default'], '僅完整驗證')
        self.assertEqual(mode['options'], ['僅完整驗證', '建立並測試 SDK 候選版', '自動發布 SDK 正式版'])
        jobs = full['jobs']
        producer, consumer, publish = (jobs['sdk-' + key] for key in ('producer', 'consumer', 'publish'))
        self.assertEqual(set(producer['needs']), {'changes', 'ci-result'})
        self.assertIn("needs.changes.outputs.full_build == 'true'", producer['if'])
        self.assertNotIn(mode['default'], producer['if'])
        for option in mode['options'][1:]:
            self.assertIn("inputs.sdk_mode == '" + option + "'", producer['if'])
        self.assertEqual(consumer['needs'], 'sdk-producer')
        self.assertFalse(any('checkout' in step.get('uses', '') for step in consumer['steps']))
        self.assertEqual(set(publish['needs']), {'changes', 'ci-result', 'sdk-producer', 'sdk-consumer'})
        for role in ('ci-result', 'sdk-producer', 'sdk-consumer'):
            self.assertIn("needs." + role + ".result == 'success'", publish['if'])
        self.assertIn("github.ref == 'refs/heads/main'", publish['if'])
        self.assertIn("inputs.sdk_mode == '自動發布 SDK 正式版'", publish['if'])
        self.assertEqual(producer['permissions'], {'contents': 'read'})
        self.assertEqual(consumer['permissions'], {'contents': 'read'})
        self.assertEqual(publish['permissions']['contents'], 'write')
        downloads = [s['with'] for s in publish['steps'] if 'download-artifact' in s.get('uses', '')]
        self.assertEqual({d['name'] for d in downloads}, {'Windows-2D-SDK-candidate', 'SDK-consumer-evidence'})
        self.assertTrue(all(set(d) == {'name', 'path'} for d in downloads))
        commands = '\n'.join(step.get('run', '') for step in publish['steps'])
        self.assertLess(commands.index('VerifyPromotion.py'), commands.index('gh release create'))
        self.assertIn('--verify-tag', commands)
        package = '\n'.join(step.get('run', '') for step in producer['steps'])
        self.assertIn('NextVersion.py', package)
        self.assertIn('--version $env:SDK_VERSION', package)
        self.assertLess(commands.index('NextVersion.py --expect'), commands.index('gh release create'))
        self.assertNotIn('cmake --build', commands)
        self.assertNotIn('--clobber', commands)
        for retired in ('windows-2d-sdk.yml', 'windows-2d-sdk-release.yml'):
            self.assertFalse((ROOT / '.github/workflows' / retired).exists())

    def test_full_validation_retains_independent_manual_producer(self):
        full = workflow('build.yml')
        self.assertEqual(full['name'], '02 完整驗證與 Windows 2D SDK 發布')
        self.assertEqual(set(full['on']), {'workflow_dispatch'})
        self.assertIn('ci-result', full['jobs'])
        desktop = '\n'.join(step.get('run', '') for step in full['jobs']['desktop']['steps'])
        self.assertIn('ctest --preset', desktop)
        self.assertIn('NexoraShowcasePackageDevelopmentEvidence', desktop)
        self.assertIn('build-contract', full['jobs'])
        self.assertIn('editor-linux-display', full['jobs'])
        self.assertIn('cloud-priorities-candidate', full['jobs'])
        # Only Full Validation can qualify a source for publication.
        for name in ('release.yml', 'editor-release.yml'):
            text = (ROOT / '.github/workflows' / name).read_text()
            self.assertIn('build.yml', text)
            self.assertIn('event=workflow_dispatch', text)
            self.assertNotIn('desktop-compile.yml', text)


if __name__ == '__main__':
    unittest.main()
