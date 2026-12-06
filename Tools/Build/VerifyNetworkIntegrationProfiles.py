"""Inspect configured source/target graphs; invoked only by manually requested native CI."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def verify(root, cmake, directory, options, enabled):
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
    by_name = {t['name']:t for t in model['configurations'][0]['targets']}
    sources = json.loads((directory / 'compile_commands.json').read_text())
    own = [Path(s['file']).name for s in sources
           if '/Engine/NetworkIntegration/' in s['file'].replace('\\', '/')]
    name = 'NexoraNetworkIntegration'
    flag = 'ON' if enabled else 'OFF'
    assert f'NEXORA_ENABLE_NETWORK_RUNTIME_BRIDGE:BOOL={flag}\n' in (directory / 'CMakeCache.txt').read_text()
    if enabled:
        assert name in by_name and sorted(own) == ['CharacterPrediction.cpp','ReplicatedWorld.cpp']
        target = json.loads((reply / by_name[name]['jsonFile']).read_text())
        expected = 'STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY'
        assert target['type'] == expected
        dependencies = {d['id'] for d in target.get('dependencies', [])}
        assert {by_name[n]['id'] for n in ('NexoraNetwork', 'NexoraRuntime')}.issubset(dependencies)
    else:
        assert name not in by_name and not own
    for owner, forbidden in [('NexoraNetwork', ('NexoraRuntime', name)),
                             ('NexoraRuntime', ('NexoraNetwork', name))]:
        if owner in by_name:
            target = json.loads((reply / by_name[owner]['jsonFile']).read_text())
            ids = {d['id'] for d in target.get('dependencies', [])}
            assert not {by_name[n]['id'] for n in forbidden if n in by_name}.intersection(ids)
    network_sources = [Path(s['file']).name for s in sources
                       if '/Engine/Network/' in s['file'].replace('\\', '/')]
    expected_network = ['Dormancy.cpp','EntityMapping.cpp','Prediction.cpp','Replication.cpp',
                        'ServerRuntime.cpp','SocketProvider.cpp','Transport.cpp','RemoteDiagnostics.cpp',
                        'NativeSocketProvider.cpp','DatagramTransport.cpp','DtlsSocket.cpp','DatagramRouter.cpp',
                        'MessageChannel.cpp','SnapshotStream.cpp']
    if 'NexoraNetwork' in by_name:
        assert sorted(network_sources) == sorted(expected_network)
        target = json.loads((reply/by_name['NexoraNetwork']['jsonFile']).read_text())
        assert target['type'] == ('STATIC_LIBRARY' if '-DNEXORA_LINK_MODE=Monolithic' in options else 'SHARED_LIBRARY')
    else:
        assert not network_sources
    print(directory.name, 'bridge enabled' if enabled else 'bridge target/source stripped')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', type=Path, required=True)
    parser.add_argument('--cmake', required=True)
    args = parser.parse_args()
    cases = [
        ('development', [], True),
        ('disabled', ['-DNEXORA_ENABLE_NETWORK_RUNTIME_BRIDGE=OFF'], False),
        ('network-off', ['-DNEXORA_ENABLE_NETWORK=OFF', '-DNEXORA_ENABLE_DEDICATED_SERVER=OFF'], False),
        ('simulation-off', ['-DNEXORA_ENABLE_GAMEPLAY_SIMULATION=OFF', '-DNEXORA_ENABLE_AI_RUNTIME_BRIDGE=OFF'], False),
        ('minimal', ['-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Minimal'], True),
        ('full-monolithic', ['-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Full', '-DNEXORA_LINK_MODE=Monolithic'], True),
        ('dedicated', ['-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_SHIPPING_PROFILE=Dedicated'], False),
        ('headless', ['-DNEXORA_HEADLESS=ON'], False),
    ]
    with tempfile.TemporaryDirectory(prefix='nexora-network-integration-') as temp:
        for name, options, enabled in cases:
            verify(args.root.resolve(), args.cmake, Path(temp) / name, options, enabled)
    print('CHARACTER_AUTHORITY_PROFILES graphs=8 source_stripping=1 no_reverse_dependencies=1')
    print('REPLICATED_TRANSFORM_WORLD_PROFILES graphs=8 bridge_sources=2 network_sources=14 stripping=1 no_reverse_dependencies=1')
    print('SNAPSHOT_STREAM_PROFILES graphs=8 sources=14 source_stripping=1 no_reverse_dependencies=1')


if __name__ == '__main__':
    main()
