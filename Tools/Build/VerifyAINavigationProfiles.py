"""Inspect actual configured AI navigation source graphs; manual native CI only."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def verify(root, cmake, directory, options, bridge, navigation):
    query = directory / '.cmake/api/v1/query'
    query.mkdir(parents=True)
    (query / 'codemodel-v2').touch()
    subprocess.run([cmake, '-S', str(root), '-B', str(directory), '-G', 'Ninja',
                    '-DCMAKE_BUILD_TYPE=Development', '-DBUILD_TESTING=OFF',
                    '-DNEXORA_ENABLE_NATIVE_BACKENDS=OFF', '-DNEXORA_ENABLE_WINDOW_PRESENTATION=OFF',
                    '-DNEXORA_ENABLE_EDITOR=OFF', '-DNEXORA_ENABLE_ZIG_GAMEPLAY=OFF',
                    '-DNEXORA_ENABLE_SLANG=OFF', '-DNEXORA_ENABLE_MIMALLOC=OFF',
                    *options], check=True, capture_output=True, text=True)
    reply = directory / '.cmake/api/v1/reply'
    index = json.loads(next(reply.glob('index-*.json')).read_text())
    model = json.loads((reply / index['reply']['codemodel-v2']['jsonFile']).read_text())
    by_name = {t['name']: t for t in model['configurations'][0]['targets']}
    sources = json.loads((directory / 'compile_commands.json').read_text())
    assert len([s for s in sources if s['file'].replace('\\', '/').endswith('/Engine/AI/src/NavMeshStreaming.cpp')]) == 1
    header = (root / 'Engine/AI/include/Nexora/AI/NavMeshStreaming.h').read_text()
    assert ''.join(header.split()).count('boolApplyTiles(std::span<constNavMeshTile>updates,std::span<constNavMeshTileId>removals={});') == 2
    ai = json.loads((reply / by_name['NexoraAI']['jsonFile']).read_text())
    modules = {m['name']: m['dependencies'] for m in
               json.loads((root / 'Config/Modules/modules.json').read_text())['modules']}
    assert modules['AI'] == ['Core']
    # Codemodel also lists PUBLIC transitive targets, such as Core's Foundation dependency.
    closure, pending = set(), list(modules['AI'])
    while pending:
        module = pending.pop()
        if module not in closure:
            closure.add(module)
            pending.extend(modules[module])
    allowed = {by_name['Nexora' + m]['id'] for m in closure if 'Nexora' + m in by_name}
    dependencies = {d['id'] for d in ai.get('dependencies', [])}
    assert by_name['NexoraCore']['id'] in dependencies and dependencies <= allowed, (dependencies, allowed)
    own = sorted(Path(s['file']).name for s in sources
                 if '/Engine/AIIntegration/' in s['file'].replace('\\', '/'))
    name = 'NexoraAIIntegration'
    if bridge:
        assert name in by_name
        expected_sources = ['IntentAdapter.cpp']
        if navigation:
            expected_sources += ['NavMeshCellStreamer.cpp', 'NavMeshCharacterFollower.cpp', 'NavMeshCharacterNavigation.cpp']
        assert own == sorted(expected_sources), own
        target = json.loads((reply / by_name[name]['jsonFile']).read_text())
        expected = 'STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY'
        assert target['type'] == expected
        dependencies = {d['id'] for d in target.get('dependencies', [])}
        assert {by_name[n]['id'] for n in ('NexoraAI', 'NexoraRuntime')}.issubset(dependencies)
    else:
        assert name not in by_name and not own, (directory.name, own)
    for owner, forbidden in [('NexoraAI', ('NexoraRuntime', name, 'NexoraRHI', 'NexoraRenderer')),
                             ('NexoraRuntime', ('NexoraAI', name))]:
        if owner in by_name:
            target = json.loads((reply / by_name[owner]['jsonFile']).read_text())
            ids = {d['id'] for d in target.get('dependencies', [])}
            assert not {by_name[n]['id'] for n in forbidden if n in by_name}.intersection(ids)
    print(directory.name, 'bridge=' + str(bridge), 'navigation=' + str(navigation))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', type=Path, required=True)
    parser.add_argument('--cmake', required=True)
    args = parser.parse_args()
    cases = [
        ('development', [], True, True),
        ('disabled', ['-DNEXORA_ENABLE_AI_RUNTIME_BRIDGE=OFF'], False, False),
        ('large-world-off', ['-DNEXORA_ENABLE_LARGE_WORLD=OFF'], True, False),
        ('simulation-off', ['-DNEXORA_ENABLE_GAMEPLAY_SIMULATION=OFF', '-DNEXORA_ENABLE_AI_RUNTIME_BRIDGE=OFF'], False, False),
        ('minimal', ['-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal'], True, True),
        ('full-monolithic', ['-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Full', '-DNEXORA_LINK_MODE=Monolithic'], True, True),
        # Dedicated is a content profile, not HEADLESS: CPU Runtime/gameplay remain available.
        ('dedicated', ['-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated'], True, True),
        ('headless', ['-DNEXORA_HEADLESS=ON'], False, False),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-ai-navigation-') as temp:
        for name, options, bridge, navigation in cases:
            verify(args.root.resolve(), args.cmake, Path(temp) / name, options, bridge, navigation)
    print('AI_NAVIGATION_PROFILES graphs=8 source_stripping=1 no_reverse_dependencies=1')
    print('NAVMESH_BATCH_PROFILES graphs8=1 streaming_source=1 transaction_apis2=1 core_only=1 headless=1 no_reverse_dependencies=1')


if __name__ == '__main__':
    main()
