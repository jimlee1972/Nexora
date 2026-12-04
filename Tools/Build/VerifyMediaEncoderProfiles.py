"""Actual configured encoder SDK/source graphs; manual native CI only, never local static validation."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def configure(root, cmake, directory, options):
    query = directory / '.cmake/api/v1/query'
    query.mkdir(parents=True)
    (query / 'codemodel-v2').touch()
    return subprocess.run([cmake, '-S', str(root), '-B', str(directory), '-G', 'Ninja',
        '-DCMAKE_BUILD_TYPE=Development', '-DBUILD_TESTING=OFF',
        '-DNEXORA_ENABLE_NATIVE_BACKENDS=OFF', '-DNEXORA_ENABLE_WINDOW_PRESENTATION=OFF',
        '-DNEXORA_ENABLE_EDITOR=OFF', '-DNEXORA_ENABLE_ZIG_GAMEPLAY=OFF',
        '-DNEXORA_ENABLE_SLANG=OFF', '-DNEXORA_ENABLE_MIMALLOC=OFF',
        '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON', *options], capture_output=True, text=True)


def verify(root, cmake, directory, options, enabled):
    result = configure(root, cmake, directory, options)
    if result.returncode:
        raise RuntimeError(f'{directory.name}: configure failed\n{result.stdout}\n{result.stderr}')
    reply = directory / '.cmake/api/v1/reply'
    index = json.loads(next(reply.glob('index-*.json')).read_text())
    model = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    names = {t['name']: t for t in model['configurations'][0]['targets']}
    sources = json.loads((directory / 'compile_commands.json').read_text())
    own = [Path(s['file']).name for s in sources if '/Engine/MediaEncoder/' in s['file'].replace('\\', '/')]
    cache = (directory / 'CMakeCache.txt').read_text()
    assert f'NEXORA_ENABLE_MEDIA_ENCODER:BOOL={"ON" if enabled else "OFF"}\n' in cache
    def target(name):
        return json.loads((reply / names[name]['jsonFile']).read_text())
    if enabled:
        assert 'NexoraMediaEncoder' in names and own == ['Capture.cpp']
        t = target('NexoraMediaEncoder')
        deps = {d['id'] for d in t.get('dependencies', [])}
        assert names['NexoraCore']['id'] in deps
        assert not {names[n]['id'] for n in ['NexoraRuntime','NexoraRHI','NexoraRenderer','NexoraMediaStreaming','NexoraMediaDecoder'] if n in names}.intersection(deps)
        assert t['type'] == ('STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY')
        if t['type'] == 'SHARED_LIBRARY':
            assert 'avcodec' in json.dumps(t)
    else:
        assert 'NexoraMediaEncoder' not in names and not own and 'NexoraEncoderFFmpeg_' not in cache
    for n in ['NexoraCore','NexoraRuntime','NexoraMediaStreaming','NexoraMediaDecoder']:
        if n in names and 'NexoraMediaEncoder' in names:
            assert names['NexoraMediaEncoder']['id'] not in {d['id'] for d in target(n).get('dependencies', [])}
    if '-DNEXORA_HEADLESS=ON' in options:
        assert not any(n in names for n in ['NexoraRuntime','NexoraRenderer','NexoraRHI'])
    print(directory.name, 'CPU capture encoding enabled' if enabled else 'target/source/SDK discovery stripped')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--root', type=Path, required=True)
    p.add_argument('--cmake', required=True)
    a = p.parse_args()
    on = '-DNEXORA_ENABLE_MEDIA_ENCODER=ON'
    cases = [
        ('default-off', [], False),
        ('enabled', [on], True),
        ('monolithic', [on, '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('explicit-off', ['-DNEXORA_ENABLE_MEDIA_ENCODER=OFF'], False),
        ('headless', [on, '-DNEXORA_HEADLESS=ON'], True),
        ('minimal', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal'], False),
        ('full', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Full', '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('dedicated', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated'], False),
        ('boundary-only', ['-DNEXORA_ENABLE_CAPTURE_ENCODER=ON'], False),
        ('shared-sdk', [on, '-DNEXORA_ENABLE_MEDIA_STREAMING=ON', '-DNEXORA_ENABLE_MEDIA_DECODER=ON'], True),
        ('off-no-sdk', ['-DCMAKE_DISABLE_FIND_PACKAGE_PkgConfig=ON'], False),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-media-encoder-') as temp:
        for name, options, enabled in cases:
            verify(a.root.resolve(), a.cmake, Path(temp) / name, options, enabled)
        missing = configure(a.root.resolve(), a.cmake, Path(temp) / 'missing-sdk', [on, '-DCMAKE_DISABLE_FIND_PACKAGE_PkgConfig=ON'])
        assert missing.returncode and 'Engine/MediaEncoder' in missing.stdout + missing.stderr
    print('CAPTURE_ENCODER_PROFILES graphs=12 core_only=1 headless=1 shared_sdk=1 stripping=1 missing_sdk=1')


if __name__ == '__main__':
    main()
