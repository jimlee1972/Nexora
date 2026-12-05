"""Inspect actual configured motion-matching character graphs in manual native CI only."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def verify(root, cmake, directory, options, matching, bridge):
    query = directory / '.cmake/api/v1/query'
    query.mkdir(parents=True)
    (query / 'codemodel-v2').touch()
    result = subprocess.run([cmake, '-S', str(root), '-B', str(directory), '-G', 'Ninja',
        '-DCMAKE_BUILD_TYPE=Development', '-DBUILD_TESTING=OFF',
        '-DNEXORA_ENABLE_NATIVE_BACKENDS=OFF', '-DNEXORA_ENABLE_WINDOW_PRESENTATION=OFF',
        '-DNEXORA_ENABLE_EDITOR=OFF', '-DNEXORA_ENABLE_ZIG_GAMEPLAY=OFF',
        '-DNEXORA_ENABLE_AI_RUNTIME_BRIDGE=OFF',
        '-DNEXORA_ENABLE_SLANG=OFF', '-DNEXORA_ENABLE_MIMALLOC=OFF',
        '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON', *options], capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(f'{directory.name}: configure failed\n{result.stdout}\n{result.stderr}')
    reply = directory / '.cmake/api/v1/reply'
    index = json.loads(next(reply.glob('index-*.json')).read_text())
    model = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    names = {t['name']: t for t in model['configurations'][0]['targets']}
    sources = json.loads((directory / 'compile_commands.json').read_text())
    own = [Path(s['file']).name for s in sources
           if '/Engine/MotionMatchingIntegration/' in s['file'].replace('\\', '/')]
    cache = (directory / 'CMakeCache.txt').read_text()
    for option, enabled in [('NEXORA_ENABLE_MOTION_MATCHING', matching),
                            ('NEXORA_ENABLE_MOTION_MATCHING_RUNTIME_BRIDGE', bridge)]:
        assert f'{option}:BOOL={"ON" if enabled else "OFF"}\n' in cache
    def target(name):
        return json.loads((reply / names[name]['jsonFile']).read_text())
    def dependencies(name):
        return {d['id'] for d in target(name).get('dependencies', [])}
    if bridge:
        assert own == ['CharacterRuntime.cpp'] and 'NexoraMotionMatchingIntegration' in names
        assert {names[n]['id'] for n in ['NexoraMotionMatching', 'NexoraRuntime']}.issubset(
            dependencies('NexoraMotionMatchingIntegration'))
        assert target('NexoraMotionMatchingIntegration')['type'] == (
            'STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY')
    else:
        assert not own and 'NexoraMotionMatchingIntegration' not in names
    assert ('NexoraMotionMatching' in names) == matching
    for name in ['NexoraAnimation', 'NexoraPoseSearch']:
        if name in names:
            assert dependencies(name) == {names['NexoraFoundation']['id']}
    matching_sources = [Path(s['file']).name for s in sources if '/Engine/MotionMatching/' in s['file'].replace('\\', '/')]
    assert sorted(matching_sources) == (['MotionFeatureBaker.cpp', 'MotionMatching.cpp'] if matching else [])
    if matching:
        assert not {names[n]['id'] for n in ['NexoraRuntime', 'NexoraMotionMatchingIntegration',
                    'NexoraRenderer', 'NexoraRHI'] if n in names}.intersection(dependencies('NexoraMotionMatching'))
    if 'NexoraRuntime' in names:
        assert not {names[n]['id'] for n in ['NexoraMotionMatchingIntegration', 'NexoraMotionMatching',
                    'NexoraAnimation', 'NexoraPoseSearch'] if n in names}.intersection(dependencies('NexoraRuntime'))
    if '-DNEXORA_HEADLESS=ON' in options:
        assert not any(n in names for n in ['NexoraMotionMatchingIntegration', 'NexoraMotionMatching',
                                           'NexoraRuntime', 'NexoraRenderer', 'NexoraRHI'])
    print(directory.name, 'character owner enabled' if bridge else 'target/source stripped')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--root', type=Path, required=True)
    p.add_argument('--cmake', required=True)
    a = p.parse_args()
    on = ['-DNEXORA_ENABLE_MOTION_MATCHING=ON', '-DNEXORA_ENABLE_MOTION_MATCHING_RUNTIME_BRIDGE=ON']
    cases = [
        ('default-off', [], False, False),
        ('enabled', on, True, True),
        ('monolithic', [*on, '-DNEXORA_LINK_MODE=Monolithic'], True, True),
        ('bridge-off', [*on, '-DNEXORA_ENABLE_MOTION_MATCHING_RUNTIME_BRIDGE=OFF'], True, False),
        ('matching-off', [*on, '-DNEXORA_ENABLE_MOTION_MATCHING=OFF'], False, False),
        ('animation-off', [*on, '-DNEXORA_ENABLE_ANIMATION_V2=OFF'], False, False),
        ('search-off', [*on, '-DNEXORA_ENABLE_POSE_SEARCH=OFF'], False, False),
        ('simulation-off', [*on, '-DNEXORA_ENABLE_GAMEPLAY_SIMULATION=OFF'], True, False),
        ('minimal', [*on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal'], False, False),
        ('full', [*on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Full',
                  '-DNEXORA_LINK_MODE=Monolithic'], True, True),
        ('dedicated', [*on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated'], False, False),
        ('headless', [*on, '-DNEXORA_HEADLESS=ON'], False, False),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-motion-character-') as temp:
        for name, options, matching, bridge in cases:
            verify(a.root.resolve(), a.cmake, Path(temp) / name, options, matching, bridge)
    print('MOTION_MATCHING_CHARACTER_PROFILES graphs=12 source_stripping=1 no_reverse_dependencies=1')


if __name__ == '__main__':
    main()
