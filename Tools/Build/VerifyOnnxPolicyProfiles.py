"""Check actual configured optional CPU inference graphs inside manually initiated native CI."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def verify(root, cmake, sdk, directory, options, enabled):
    query = directory / '.cmake/api/v1/query'
    query.mkdir(parents=True)
    (query / 'codemodel-v2').touch()
    subprocess.run([cmake, '-S', str(root), '-B', str(directory), '-G', 'Ninja',
                    '-DCMAKE_BUILD_TYPE=Development', '-DBUILD_TESTING=OFF',
                    '-DNEXORA_ENABLE_NATIVE_BACKENDS=OFF', '-DNEXORA_ENABLE_WINDOW_PRESENTATION=OFF',
                    '-DNEXORA_ENABLE_EDITOR=OFF', '-DNEXORA_ENABLE_ZIG_GAMEPLAY=OFF',
                    '-DNEXORA_ENABLE_SLANG=OFF', '-DNEXORA_ENABLE_MIMALLOC=OFF',
                    f'-DNEXORA_ONNXRUNTIME_ROOT={sdk}', *options],
                   check=True, capture_output=True, text=True)
    reply = directory / '.cmake/api/v1/reply'
    index = json.loads(next(reply.glob('index-*.json')).read_text())
    model = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    names = {t['name']:t for t in model['configurations'][0]['targets']}
    sources = json.loads((directory / 'compile_commands.json').read_text())
    own = [Path(s['file']).name for s in sources if '/Engine/AIInference/' in s['file'].replace('\\', '/')]
    name = 'NexoraAIInference'
    if enabled:
        assert name in names and own == ['OnnxPolicyRuntime.cpp']
        target = json.loads((reply / names[name]['jsonFile']).read_text())
        expected = 'STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY'
        assert target['type'] == expected
        assert names['NexoraAI']['id'] in {d['id'] for d in target.get('dependencies', [])}
        assert str(sdk / 'include') in json.dumps(target)
        if expected == 'SHARED_LIBRARY':
            assert str(sdk / 'lib') in json.dumps(target)
    else:
        assert name not in names and not own
    ai = json.loads((reply / names['NexoraAI']['jsonFile']).read_text())
    environment_sources = [s for s in sources
                           if s['file'].replace('\\', '/').endswith('/Engine/AI/src/SelfPlayJobs.cpp')]
    assert len(environment_sources) == 1, 'owning environment jobs must compile in every AI profile'
    orchestration_sources = [s for s in sources
                             if s['file'].replace('\\', '/').endswith('/Engine/AI/src/SelfPlayOrchestration.cpp')]
    assert len(orchestration_sources) == 1, 'owning orchestration must compile in every AI profile'
    episode_header = (root / 'Engine/AI/include/Nexora/AI/SelfPlayOrchestration.h').read_text()
    assert 'bool BeginEpisode(SelfPlayWorldId world, std::uint64_t seed, std::uint64_t epoch);' in episode_header
    assert 'boolBeginEpisode(SelfPlayWorldIdworld,std::uint64_tseed,std::uint64_tepoch,std::unique_ptr<IPolicyRuntime>policy);' in ''.join(episode_header.split())
    experience_sources = [s for s in sources
                          if s['file'].replace('\\', '/').endswith('/Engine/AI/src/SelfPlayExperience.cpp')]
    assert len(experience_sources) == 1, 'owning experience codec must be present in every AI profile'
    dependencies = {d['id'] for d in ai.get('dependencies', [])}
    assert names['NexoraCore']['id'] in dependencies
    assert not {names[n]['id'] for n in (name, 'NexoraRuntime', 'NexoraRenderer', 'NexoraRHI') if n in names}.intersection(dependencies)
    if '-DNEXORA_HEADLESS=ON' in options:
        assert not any(n in names for n in ('NexoraRuntime', 'NexoraRenderer', 'NexoraRHI'))
    print(directory.name, 'CPU inference enabled' if enabled else 'target/source stripped')


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--root', type=Path, required=True)
    p.add_argument('--cmake', required=True)
    p.add_argument('--sdk', type=Path, required=True)
    a = p.parse_args()
    cases = [
        ('default-off', [], False),
        ('enabled', ['-DNEXORA_ENABLE_AI_ONNX=ON'], True),
        ('explicit-off', ['-DNEXORA_ENABLE_AI_ONNX=OFF', '-DNEXORA_ONNXRUNTIME_ROOT=/missing-not-consumed'], False),
        ('minimal', ['-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal', '-DNEXORA_ENABLE_AI_ONNX=ON'], True),
        ('full-monolithic', ['-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_LINK_MODE=Monolithic', '-DNEXORA_ENABLE_AI_ONNX=ON'], True),
        ('dedicated', ['-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated', '-DNEXORA_ENABLE_AI_ONNX=ON'], True),
        ('headless-enabled', ['-DNEXORA_HEADLESS=ON', '-DNEXORA_ENABLE_AI_ONNX=ON'], True),
        ('headless-off', ['-DNEXORA_HEADLESS=ON'], False),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-onnx-profiles-') as temp:
        for name, options, enabled in cases:
            verify(a.root.resolve(), a.cmake, a.sdk.resolve(), Path(temp) / name, options, enabled)
        missing = subprocess.run([a.cmake, '-S', str(a.root.resolve()), '-B', str(Path(temp) / 'missing-sdk'),
            '-G', 'Ninja', '-DBUILD_TESTING=OFF', '-DNEXORA_ENABLE_NATIVE_BACKENDS=OFF',
            '-DNEXORA_ENABLE_WINDOW_PRESENTATION=OFF', '-DNEXORA_ENABLE_EDITOR=OFF',
            '-DNEXORA_ENABLE_AI_ONNX=ON', '-DNEXORA_ONNXRUNTIME_ROOT=/missing-sdk-must-refuse'],
            capture_output=True, text=True, check=False)
        assert missing.returncode != 0 and 'explicit ONNX Runtime SDK root' in missing.stderr
        print('missing-sdk: enabled backend refused without SDK')
    print('SELF_PLAY_JOBS_PROFILES graphs8=1 environment_source=1 core_dependency=1 no_reverse_edges=1 headless=1 optional_onnx=1')
    print('SELF_PLAY_ORCHESTRATION_PROFILES graphs8=1 coordinator_source=1 core_dependency=1 no_reverse_edges=1 headless=1 optional_onnx=1')
    print('SELF_PLAY_EXPERIENCE_PROFILES graphs8=1 experience_source=1 core_dependency=1 no_reverse_edges=1 headless=1 optional_onnx=1')
    print('SELF_PLAY_EPISODES_PROFILES graphs8=1 coordinator_source=1 episode_api=1 core_dependency=1 no_reverse_edges=1 headless=1 optional_onnx=1')
    print('SELF_PLAY_POLICY_PROFILES graphs8=1 coordinator_source=1 replacement_api=1 retained_api=1 core_dependency=1 no_reverse_edges=1 headless=1 optional_onnx=1')


if __name__ == '__main__':
    main()
