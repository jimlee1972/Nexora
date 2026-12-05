"""Inspect actual configured PCM AudioPlayback graphs only inside manual native CI."""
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
    own = [Path(s['file']).name for s in sources if '/Engine/AudioPlayback/' in s['file'].replace('\\', '/')]
    cache = (directory / 'CMakeCache.txt').read_text()
    assert f'NEXORA_ENABLE_AUDIO_PLAYBACK:BOOL={"ON" if enabled else "OFF"}\n' in cache
    def target(name):
        return json.loads((reply / names[name]['jsonFile']).read_text())
    wave = [s for s in sources if s['file'].replace('\\', '/').endswith('/Engine/Runtime/src/Wave.cpp')]
    assert len(wave) == (1 if 'NexoraRuntime' in names else 0)
    if enabled:
        assert 'NexoraAudioPlayback' in names and set(own) == {'AudioPlayback.cpp','Dsp.cpp','Timeline.cpp','Spatial.cpp','Convolution.cpp','Preparation.cpp','Fade.cpp','Impulse.cpp','Auxiliary.cpp'} and len(own)==9
        t = target('NexoraAudioPlayback')
        deps = {d['id'] for d in t.get('dependencies', [])}
        assert names['NexoraRuntime']['id'] in deps and names['NexoraCore']['id'] in deps
        assert t['type'] == ('STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY')
        assert names['NexoraAudioPlayback']['id'] not in {d['id'] for d in target('NexoraRuntime').get('dependencies', [])}
    else:
        assert 'NexoraAudioPlayback' not in names and not own
    if '-DNEXORA_HEADLESS=ON' in options:
        assert not any(n in names for n in ['NexoraAudioPlayback', 'NexoraRuntime', 'NexoraRenderer', 'NexoraRHI'])
    print(directory.name, int(enabled))  # Keep all proof lines within CTest's successful-output cap.


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--root', type=Path, required=True)
    p.add_argument('--cmake', required=True)
    args = p.parse_args()
    on = '-DNEXORA_ENABLE_AUDIO_PLAYBACK=ON'
    cases = [
        ('default-off', [], False),
        ('enabled', [on], True),
        ('monolithic', [on, '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('explicit-off', ['-DNEXORA_ENABLE_AUDIO_PLAYBACK=OFF'], False),
        ('presentation-off', [on, '-DNEXORA_ENABLE_PRESENTATION=OFF'], False),
        ('minimal', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal'], False),
        ('full', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Full', '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('dedicated', [on, '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated'], False),
        ('headless', [on, '-DNEXORA_HEADLESS=ON'], False),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-audio-playback-') as temp:
        for name, options, enabled in cases:
            verify(args.root.resolve(), args.cmake, Path(temp) / name, options, enabled)

    print('AUDIO_AUXILIARY_PROFILES graphs=9 sources=9 core_jobs=1 no_reverse_edges=1 stripping=1')
    print('AUDIO_IMPULSE_PROFILES graphs=9 sources=9 runtime_wave=1 core_jobs=1 no_reverse_edges=1 stripping=1')
    print('AUDIO_DSP_FADE_PROFILES graphs=9 sources=9 core_jobs=1 no_reverse_edges=1 stripping=1')
    print('AUDIO_DSP_PREPARATION_PROFILES graphs=9 sources=9 core_jobs=1 no_reverse_edges=1 stripping=1')
    print('AUDIO_CONVOLUTION_PROFILES graphs=9 sources=9 no_reverse_edges=1 stripping=1')
    print('AUDIO_SPATIAL_PROFILES graphs=9 sources=9 no_reverse_edges=1 stripping=1')
    print('AUDIO_TIMELINE_PROFILES graphs=9 sources=9 no_reverse_edges=1 stripping=1')
    print('AUDIO_DSP_AUTOMATION_PROFILES graphs=9 sources=9 no_reverse_edges=1 stripping=1')
    print('AUDIO_DSP_GRAPH_PROFILES graphs=9 sources=9 no_reverse_edges=1 stripping=1')
    print('AUDIO_DSP_PROFILES graphs=9 sources=9 no_reverse_edges=1 stripping=1')


if __name__ == '__main__':
    main()
