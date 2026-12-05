"""Inspect actual configured CPU MediaDecoder graphs only inside manual native CI."""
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
    own = [Path(s['file']).name for s in sources if '/Engine/MediaDecoder/' in s['file'].replace('\\', '/')]
    cache = (directory / 'CMakeCache.txt').read_text()
    assert f'NEXORA_ENABLE_MEDIA_DECODER:BOOL={"ON" if enabled else "OFF"}\n' in cache
    def target(name):
        return json.loads((reply / names[name]['jsonFile']).read_text())
    if enabled:
        assert 'NexoraMediaDecoder' in names and sorted(own) == ['Audio.cpp', 'Av.cpp', 'Decoder.cpp']
        t = target('NexoraMediaDecoder')
        deps = {d['id'] for d in t.get('dependencies', [])}
        assert names['NexoraMediaStreaming']['id'] in deps
        if t['type'] == 'SHARED_LIBRARY':
            assert 'avcodec' in json.dumps(t)
        assert t['type'] == ('STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY')
    else:
        assert 'NexoraMediaDecoder' not in names and not own
        assert 'NexoraFFmpeg_' not in cache
    if 'NexoraMediaStreaming' in names:
        stream = target('NexoraMediaStreaming')
        assert 'avcodec' not in json.dumps(stream)
        if enabled:
            assert names['NexoraMediaDecoder']['id'] not in {d['id'] for d in stream.get('dependencies', [])}
    if 'NexoraRuntime' in names:
        assert not {names[n]['id'] for n in ['NexoraMediaDecoder'] if n in names}.intersection(
            d['id'] for d in target('NexoraRuntime').get('dependencies', []))
    if '-DNEXORA_HEADLESS=ON' in options:
        assert not any(n in names for n in ['NexoraMediaDecoder', 'NexoraRuntime', 'NexoraRenderer', 'NexoraRHI'])
    print(directory.name, 'CPU media decoding enabled' if enabled else 'target/source stripped')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--root', type=Path, required=True)
    p.add_argument('--cmake', required=True)
    args = p.parse_args()
    on = '-DNEXORA_ENABLE_MEDIA_DECODER=ON'
    media = '-DNEXORA_ENABLE_MEDIA_STREAMING=ON'
    cases = [
        ('default-off', [], False),
        ('enabled', [media, on], True),
        ('monolithic', [media, on, '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('explicit-off', ['-DNEXORA_ENABLE_MEDIA_DECODER=OFF'], False),
        ('transport-off', [on, '-DNEXORA_ENABLE_MEDIA_STREAMING=OFF'], False),
        ('transport-only', [media], False),
        ('minimal', [media, on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal'], False),
        ('full', [media, on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Full', '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('dedicated', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated'], False),
        ('headless', [on, '-DNEXORA_HEADLESS=ON'], False),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-media-decoder-') as temp:
        for name, options, enabled in cases:
            verify(args.root.resolve(), args.cmake, Path(temp) / name, options, enabled)
    print('MEDIA_AV_PROFILES graphs=10 sources=3 no_reverse_dependencies=1 stripping=1')


if __name__ == '__main__':
    main()
