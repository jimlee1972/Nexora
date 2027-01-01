"""Read-only source/provenance inspection. Does not configure, build, import fixtures or run CTest."""
import hashlib
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def git(*args):
    return subprocess.check_output(['git', '-C', str(ROOT), *args], text=True).strip()


def verify():
    manifest = json.loads((ROOT / 'Tools/Hardening/CloudIntegration.json').read_text())
    assert manifest['schema_version'] == 1
    assert manifest['validation_status'] == 'pending_explicit_manual_action'
    assert re.fullmatch('[0-9a-f]{40}', manifest['base_commit'])
    subprocess.run(['git', '-C', str(ROOT), 'merge-base', '--is-ancestor', manifest['base_commit'], 'HEAD'], check=True)
    assert len(manifest['components']) == 6
    expected = {}
    for component in manifest['components']:
        assert component['pr'].startswith('https://github.com/jimlee1972/Nexora/pull/')
        for key in ('source_commit', 'replayed_commit'):
            assert re.fullmatch('[0-9a-f]{40}', component[key])
        # Squash merge can discard replay ancestry/objects. Content snapshots remain mandatory;
        # inspect the original replay marker when that local object is still available.
        available = subprocess.run(['git', '-C', str(ROOT), 'cat-file', '-e', component['replayed_commit'] + '^{commit}'],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
        if available:
            assert f"cherry picked from commit {component['source_commit']}" in git('show', '-s', '--format=%B', component['replayed_commit'])
        expected.update(component['source_files'])
    mismatches = []
    for path, original in expected.items():
        assert not Path(path).is_absolute() and '..' not in Path(path).parts
        adjustment = manifest['integration_adjustments'].get(path)
        if adjustment:
            assert adjustment['reason']
            original = adjustment['integrated_blob']
        actual = git('hash-object', '--', path) if (ROOT / path).is_file() else 'missing'
        if actual != original:
            mismatches.append(f'{path}: expected {original}, found {actual}')
    if mismatches:
        raise AssertionError('Unexplained component changes:\n' + '\n'.join(sorted(mismatches)))
    assert set(manifest['integration_adjustments']).issubset(expected)
    modules = json.loads((ROOT / 'Config/Modules/modules.json').read_text())['modules']
    indexed = {module['name']: module for module in modules}
    assert indexed['RuntimeText']['dependencies'] == ['Runtime', 'Presentation']
    assert indexed['MediaStreaming']['dependencies'] == ['Runtime']
    recipe = json.loads((ROOT / 'Tools/Hardening/CloudAcceptance.json').read_text())
    assert recipe['schema_version'] == 1 and set(recipe['profiles']) == {'client', 'headless'}
    cmake_files = git('ls-files', '-z', '--', 'CMakeLists.txt', '**/CMakeLists.txt').split('\0')
    source_text = '\n'.join((ROOT / path).read_text() for path in cmake_files if path)
    declared = set(re.findall(r'add_test\s*\(\s*NAME\s+([^\s)]+)', source_text))
    # foreach-generated baseline cases are declared by an explicit known expansion below.
    declared.update('network.session_epoch_' + name for name in ('portable', 'udp', 'dtls'))
    for profile in recipe['profiles'].values():
        required = profile['tests']
        assert len(required) == len(set(required)) and required
        assert set(required).issubset(declared), set(required) - declared
    print(json.dumps({'static_provenance': 'passed', 'components': 6, 'component_files': len(expected),
                      'adjusted_files': len(manifest['integration_adjustments']),
                      'recipe_sha256': hashlib.sha256((ROOT / 'Tools/Hardening/CloudAcceptance.json').read_bytes()).hexdigest(),
                      'native_validation': 'not_run'}, sort_keys=True))


if __name__ == '__main__':
    verify()
