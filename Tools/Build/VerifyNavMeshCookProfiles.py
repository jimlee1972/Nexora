"""Inspect actual configured Recast SDK/source graphs only inside manual native CI."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def verify(root, cmake, directory, options, enabled, missing=False):
    query = directory / '.cmake/api/v1/query'
    query.mkdir(parents=True)
    (query / 'codemodel-v2').touch()
    result = subprocess.run([cmake, '-S', str(root), '-B', str(directory), '-G', 'Ninja',
        '-DCMAKE_BUILD_TYPE=Development', '-DBUILD_TESTING=OFF',
        '-DNEXORA_ENABLE_NATIVE_BACKENDS=OFF', '-DNEXORA_ENABLE_WINDOW_PRESENTATION=OFF',
        '-DNEXORA_ENABLE_EDITOR=OFF', '-DNEXORA_ENABLE_ZIG_GAMEPLAY=OFF',
        '-DNEXORA_ENABLE_SLANG=OFF', '-DNEXORA_ENABLE_MIMALLOC=OFF',
        '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON', *options], capture_output=True, text=True)
    if missing:
        assert result.returncode and 'requires Recast headers and library' in result.stdout + result.stderr
        print(directory.name, 'explicit missing Recast SDK refusal')
        return
    if result.returncode:
        raise RuntimeError(f'{directory.name}: configure failed\n{result.stdout}\n{result.stderr}')
    reply = directory / '.cmake/api/v1/reply'
    index = json.loads(next(reply.glob('index-*.json')).read_text())
    model = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    names = {t['name']: t for t in model['configurations'][0]['targets']}
    sources = json.loads((directory / 'compile_commands.json').read_text())
    own = [Path(s['file']).name for s in sources if '/Engine/NavMeshCook/' in s['file'].replace('\\', '/')]
    cache = (directory / 'CMakeCache.txt').read_text()
    assert f'NEXORA_ENABLE_NAVMESH_COOK:BOOL={"ON" if enabled else "OFF"}\n' in cache
    def target(name):
        return json.loads((reply / names[name]['jsonFile']).read_text())
    if enabled:
        assert 'NexoraNavMeshCook' in names and sorted(own) == ['Atlas.cpp', 'Cook.cpp']
        t = target('NexoraNavMeshCook')
        assert names['NexoraAI']['id'] in {d['id'] for d in t.get('dependencies', [])}
        assert t['type'] == ('STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY')
        assert names['NexoraNavMeshCook']['id'] not in {d['id'] for d in target('NexoraAI').get('dependencies', [])}
        if t['type'] == 'SHARED_LIBRARY':
            link = ' '.join(e['fragment'] for e in t['link']['commandFragments'])
            assert 'Recast' in link
        for source in sources:
            if '/Engine/AI/' in source['file'].replace('\\', '/'):
                assert 'recastnavigation' not in source['command']
    else:
        assert 'NexoraNavMeshCook' not in names and not own
        assert 'NEXORA_RECAST_INCLUDE_DIR:' not in cache and 'NEXORA_RECAST_LIBRARY:' not in cache
    if '-DNEXORA_HEADLESS=ON' in options:
        assert not any(n in names for n in ['NexoraRuntime', 'NexoraRenderer', 'NexoraRHI', 'NexoraPresentation'])
    print(directory.name, 'real Recast cooker enabled' if enabled else 'target/source/SDK discovery stripped')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--root', type=Path, required=True)
    p.add_argument('--cmake', required=True)
    args = p.parse_args()
    on = '-DNEXORA_ENABLE_NAVMESH_COOK=ON'
    cases = [
        ('default-off', [], False),
        ('enabled', [on], True),
        ('monolithic', [on, '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('explicit-off', ['-DNEXORA_ENABLE_NAVMESH_COOK=OFF'], False),
        ('minimal', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal'], False),
        ('full', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Full', '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('dedicated', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated'], False),
        ('headless', [on, '-DNEXORA_HEADLESS=ON'], True),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-recast-') as temp:
        for name, options, enabled in cases:
            verify(args.root.resolve(), args.cmake, Path(temp) / name, options, enabled)
        absent = Path(temp) / 'absent'
        verify(args.root.resolve(), args.cmake, Path(temp) / 'missing-sdk', [on,
            '-DNEXORA_RECAST_INCLUDE_DIR=' + str(absent),
            '-DNEXORA_RECAST_LIBRARY=' + str(absent / 'libRecast.so')], False, True)


if __name__ == '__main__':
    main()
