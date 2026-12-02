"""Manual Action entry: exact-source configured registry, native CTest execution, strict no-skip JUnit."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]


def require(ok, message):
    if not ok:
        raise ValueError(message)


def source():
    subprocess.run(['git', '-C', str(ROOT), 'diff', 'HEAD', '--quiet', '--ignore-submodules=all'], check=True)
    return subprocess.check_output(['git', '-C', str(ROOT), 'rev-parse', 'HEAD'], text=True).strip()


def run(args):
    require(re.fullmatch('[0-9a-f]{40}', args.source_sha), 'immutable source SHA required')
    require(source() == args.source_sha, 'source changed before acceptance')
    recipe_path = ROOT / 'Tools/Hardening/CloudAcceptance.json'
    recipe = json.loads(recipe_path.read_text())
    expected = recipe['profiles'][args.profile]
    build = args.build.resolve(strict=True)
    cache = {}
    for line in (build / 'CMakeCache.txt').read_text().splitlines():
        if line.startswith(('#', '//')) or '=' not in line or ':' not in line.split('=', 1)[0]:
            continue
        key, value = line.split('=', 1)
        cache[key.split(':', 1)[0]] = value
    require(Path(cache['CMAKE_HOME_DIRECTORY']).resolve() == ROOT, 'foreign configured source tree')
    require(cache.get('NEXORA_LINK_MODE') == args.link_mode, 'configured native link mode mismatch')
    for key, value in expected['cache'].items():
        require(cache.get(key) == value, 'required backend/feature not enabled: ' + key)
    registry = json.loads(subprocess.check_output(['ctest', '--test-dir', str(build), '--show-only=json-v1'], text=True))
    actual = [test['name'] for test in registry['tests']]
    required = expected['tests']
    require(all(actual.count(name) == 1 for name in required), 'required test missing/duplicated in configured registry')
    output = build / 'cloud-acceptance'
    output.mkdir(exist_ok=True)
    report = output / (args.profile + '.xml')
    expression = '^(' + '|'.join(re.escape(name) for name in required) + ')$'
    process = subprocess.run(['ctest', '--test-dir', str(build), '--output-on-failure', '--no-tests=error',
                              '--parallel', '2', '-R', expression, '--output-junit', str(report)], timeout=2400)
    require(process.returncode == 0, 'selected native acceptance failed')
    tree = ET.parse(report).getroot()
    cases = list(tree.iter('testcase'))
    require(len(cases) == len(required) and {case.get('name') for case in cases} == set(required), 'JUnit test set mismatch')
    require(not any(list(tree.iter(tag)) for tag in ('skipped', 'failure', 'error')), 'required test skipped or failed')
    require(source() == args.source_sha, 'source changed during native tests')
    summary = {'schema_version': 1, 'profile': args.profile, 'source_sha': args.source_sha,
               'recipe_sha256': hashlib.sha256(recipe_path.read_bytes()).hexdigest(),
               'link_mode': args.link_mode, 'configuration': cache.get('CMAKE_BUILD_TYPE'),
               'tests': required, 'status': 'passed_selected_current_source_profile',
               'continuous_24h': False, 'full_v2_accepted': False}
    temporary = output / (args.profile + '.tmp')
    temporary.write_text(json.dumps(summary, sort_keys=True) + '\n')
    os.replace(temporary, output / (args.profile + '.json'))
    print(json.dumps(summary, sort_keys=True))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--profile', choices=('client', 'headless'), required=True)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--link-mode', choices=('Modular', 'Monolithic'), required=True)
    parser.add_argument('--source-sha', required=True)
    run(parser.parse_args())
