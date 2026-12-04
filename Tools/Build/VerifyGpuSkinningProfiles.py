"""Inspect actual configured GpuSkinning graphs only inside manual native CI."""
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
    own = [Path(s['file']).name for s in sources if '/Engine/GpuSkinning/' in s['file'].replace('\\', '/')]
    cache = (directory / 'CMakeCache.txt').read_text()
    assert f'NEXORA_ENABLE_GPU_SKINNING:BOOL={"ON" if enabled else "OFF"}\n' in cache
    def target(name):
        return json.loads((reply / names[name]['jsonFile']).read_text())
    if enabled:
        assert 'NexoraGpuSkinning' in names and sorted(own) == ['AdditivePose.cpp','AnimatedSkinning.cpp','PoseBlending.cpp','PoseSampling.cpp','Skinning.cpp','SynchronizedSkinning.cpp']
        t = target('NexoraGpuSkinning')
        deps = {d['id'] for d in t.get('dependencies', [])}
        assert {names[n]['id'] for n in ['NexoraAnimation','NexoraRHI']}.issubset(deps)
        assert not {names[n]['id'] for n in ['NexoraRuntime','NexoraRenderer'] if n in names}.intersection(deps)
        assert t['type'] == ('STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY')
        assert {d['id'] for d in target('NexoraAnimation').get('dependencies', [])} == {names['NexoraFoundation']['id']}
        for name in ['NexoraAnimation','NexoraRHI','NexoraRuntime']:
            if name in names:
                assert names['NexoraGpuSkinning']['id'] not in {d['id'] for d in target(name).get('dependencies', [])}
    else:
        assert 'NexoraGpuSkinning' not in names and not own
    if '-DNEXORA_HEADLESS=ON' in options:
        assert not any(n in names for n in ['NexoraGpuSkinning', 'NexoraRuntime', 'NexoraRenderer', 'NexoraRHI'])
    print(directory.name, 'compute skinning enabled' if enabled else 'target/source stripped')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--root', type=Path, required=True)
    p.add_argument('--cmake', required=True)
    args = p.parse_args()
    on = '-DNEXORA_ENABLE_GPU_SKINNING=ON'
    cases = [
        ('default-off', [], False),
        ('enabled', [on], True),
        ('monolithic', [on, '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('explicit-off', ['-DNEXORA_ENABLE_GPU_SKINNING=OFF'], False),
        ('animation-off', [on, '-DNEXORA_ENABLE_ANIMATION_V2=OFF'], False),
        ('minimal', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal'], False),
        ('full', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Full', '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('dedicated', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated'], False),
        ('headless', [on, '-DNEXORA_HEADLESS=ON'], False),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-gpu-skinning-') as temp:
        for name, options, enabled in cases:
            verify(args.root.resolve(), args.cmake, Path(temp) / name, options, enabled)


if __name__ == '__main__':
    main()
