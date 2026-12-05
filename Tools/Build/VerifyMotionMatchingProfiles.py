"""Inspect actual configured CPU MotionMatching graphs only inside manual native CI."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def verify(root, cmake, directory, options, enabled):
    query = directory / '.cmake/api/v1/query'
    query.mkdir(parents=True)
    (query / 'codemodel-v2').touch()
    result = subprocess.run([cmake, '-S', str(root), '-B', str(directory), '-G', 'Ninja',
        '-DCMAKE_BUILD_TYPE=Development', '-DBUILD_TESTING=OFF',
        '-DNEXORA_ENABLE_NATIVE_BACKENDS=OFF', '-DNEXORA_ENABLE_WINDOW_PRESENTATION=OFF',
        '-DNEXORA_ENABLE_EDITOR=OFF', '-DNEXORA_ENABLE_ZIG_GAMEPLAY=OFF',
        '-DNEXORA_ENABLE_SLANG=OFF', '-DNEXORA_ENABLE_MIMALLOC=OFF',
        '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON', *options], capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(f'{directory.name}: configure failed\n{result.stdout}\n{result.stderr}')
    reply = directory / '.cmake/api/v1/reply'
    index = json.loads(next(reply.glob('index-*.json')).read_text())
    model = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    names = {t['name']: t for t in model['configurations'][0]['targets']}
    sources = json.loads((directory / 'compile_commands.json').read_text())
    own = [Path(s['file']).name for s in sources if '/Engine/MotionMatching/' in s['file'].replace('\\', '/')]
    cache = (directory / 'CMakeCache.txt').read_text()
    assert f'NEXORA_ENABLE_MOTION_MATCHING:BOOL={"ON" if enabled else "OFF"}\n' in cache
    forbidden = {names[n]['id'] for n in ['NexoraRuntime', 'NexoraRenderer', 'NexoraRHI'] if n in names}
    def target(name):
        return json.loads((reply / names[name]['jsonFile']).read_text())
    if enabled:
        assert 'NexoraMotionMatching' in names and sorted(own) == ['MotionFeatureBaker.cpp', 'MotionMatching.cpp']
        t = target('NexoraMotionMatching')
        deps = {d['id'] for d in t.get('dependencies', [])}
        assert {names[n]['id'] for n in ['NexoraAnimation', 'NexoraPoseSearch']}.issubset(deps)
        assert not forbidden.intersection(deps)
        assert t['type'] == ('STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY')
    else:
        assert 'NexoraMotionMatching' not in names and not own
    for name in ['NexoraAnimation', 'NexoraPoseSearch']:
        if name in names:
            assert {d['id'] for d in target(name).get('dependencies', [])} == {names['NexoraFoundation']['id']}
    if 'NexoraRuntime' in names:
        assert not {names[n]['id'] for n in ['NexoraMotionMatching', 'NexoraAnimation', 'NexoraPoseSearch'] if n in names}.intersection(
            d['id'] for d in target('NexoraRuntime').get('dependencies', []))
    if '-DNEXORA_HEADLESS=ON' in options:
        assert not any(n in names for n in ['NexoraMotionMatching', 'NexoraRuntime', 'NexoraRenderer', 'NexoraRHI'])
    print(directory.name, 'CPU motion matching enabled' if enabled else 'target/source stripped')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--root', type=Path, required=True)
    p.add_argument('--cmake', required=True)
    args = p.parse_args()
    on = '-DNEXORA_ENABLE_MOTION_MATCHING=ON'
    cases = [
        ('default-off', [], False),
        ('enabled', [on], True),
        ('monolithic', [on, '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('explicit-off', ['-DNEXORA_ENABLE_MOTION_MATCHING=OFF'], False),
        ('animation-off', [on, '-DNEXORA_ENABLE_ANIMATION_V2=OFF'], False),
        ('search-off', [on, '-DNEXORA_ENABLE_POSE_SEARCH=OFF'], False),
        ('minimal', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal'], False),
        ('full', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Full', '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('dedicated', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated'], False),
        ('headless', [on, '-DNEXORA_HEADLESS=ON'], False),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-motion-matching-') as temp:
        for name, options, enabled in cases:
            verify(args.root.resolve(), args.cmake, Path(temp) / name, options, enabled)

    print('MOTION_FEATURE_PROFILES graphs=10 sources=2 no_reverse_edges=1 stripping=1')

if __name__ == '__main__':
    main()
