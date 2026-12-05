"""Inspect actual configured optional ICU paragraph graphs only inside manual native CI."""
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
        '-DNEXORA_ENABLE_NATIVE_BACKENDS=OFF', '-DNEXORA_ENABLE_WINDOW_PRESENTATION=ON',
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
    own = [Path(s['file']).name for s in sources if '/Engine/RuntimeTextLayout/' in s['file'].replace('\\', '/')]
    cache = (directory / 'CMakeCache.txt').read_text()
    assert f'NEXORA_ENABLE_RUNTIME_TEXT_LAYOUT:BOOL={"ON" if enabled else "OFF"}\n' in cache
    def target(name):
        return json.loads((reply / names[name]['jsonFile']).read_text())
    if enabled:
        assert 'NexoraRuntimeTextLayout' in names and set(own) == {'Paragraph.cpp','Editor.cpp','Presentation.cpp'} and len(own)==3
        t = target('NexoraRuntimeTextLayout')
        assert names['NexoraRuntimeText']['id'] in {d['id'] for d in t.get('dependencies', [])}
        if t['type'] == 'SHARED_LIBRARY':
            assert 'icui18n' in json.dumps(t) and 'icuuc' in json.dumps(t)
        assert t['type'] == ('STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY')
    else:
        assert 'NexoraRuntimeTextLayout' not in names and not own
        if 'NexoraRuntimeText' not in names:
            assert 'ICU_INCLUDE_DIR:PATH=' not in cache
    for name in ['NexoraRuntimeText', 'NexoraRuntime']:
        if name in names:
            t = target(name)
            assert 'icui18n' not in json.dumps(t)
            if enabled:
                assert names['NexoraRuntimeTextLayout']['id'] not in {d['id'] for d in t.get('dependencies', [])}
    if '-DNEXORA_HEADLESS=ON' in options:
        assert not any(n in names for n in ['NexoraRuntimeTextLayout', 'NexoraRuntimeText', 'NexoraRuntime', 'NexoraRenderer', 'NexoraRHI'])
    print(directory.name, 'native paragraph layout enabled' if enabled else 'target/source/ICU stripped')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--root', type=Path, required=True)
    p.add_argument('--cmake', required=True)
    args = p.parse_args()
    on = '-DNEXORA_ENABLE_RUNTIME_TEXT_LAYOUT=ON'
    text = '-DNEXORA_ENABLE_RUNTIME_TEXT=ON'
    cases = [
        ('default-off', [], False),
        ('enabled', [text, on], True),
        ('monolithic', [text, on, '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('explicit-off', [text, '-DNEXORA_ENABLE_RUNTIME_TEXT_LAYOUT=OFF'], False),
        ('text-off', [on, '-DNEXORA_ENABLE_RUNTIME_TEXT=OFF'], False),
        ('text-only', [text], False),
        ('minimal', [text, on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal'], False),
        ('full', [text, on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Full', '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('dedicated', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated'], False),
        ('headless', [on, '-DNEXORA_HEADLESS=ON'], False),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-paragraph-profiles-') as temp:
        for name, options, enabled in cases:
            verify(args.root.resolve(), args.cmake, Path(temp) / name, options, enabled)
    print('PARAGRAPH_NAVIGATION_PROFILES graphs=10 sources=3 icu_private=1 no_reverse_edges=1 stripping=1')
    print('PARAGRAPH_EDIT_VIEW_PROFILES graphs=10 sources=3 icu_private=1 no_reverse_edges=1 stripping=1')
    print('PARAGRAPH_EDIT_PROFILES graphs=10 sources=3 icu_private=1 no_reverse_edges=1 stripping=1')


if __name__ == '__main__':
    main()
