"""Manual-only actual Linux/macOS/Windows mimalloc/OpenSSL evidence; not a local preflight."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def source(expected):
    require(re.fullmatch('[0-9a-f]{40}', expected), 'immutable source required')
    subprocess.run(['git', '-C', str(ROOT), 'diff', 'HEAD', '--quiet'], check=True)
    require(subprocess.check_output(['git', '-C', str(ROOT), 'rev-parse', 'HEAD'], text=True).strip() == expected,
            'source changed')


def marker(case):
    lines = [s for s in (case.findtext('system-out') or '').splitlines() if s.startswith('NATIVE_UDP_IDLE ')]
    require(len(lines) == 1, 'missing unique actual idle heartbeat proof')
    values = {k: int(v) for k, v in (f.split('=', 1) for f in lines[0].split()[1:])}
    for k, v in dict(heartbeat_ms=5, timeout_ms=25, ticks=100, pace_ms=1, silent24=1,
                     silent25=1, lostclose24=1, lostclose25=1, application_packets=0).items():
        require(values[k] == v, 'heartbeat/timing oracle changed: ' + k)
    require(all(0 < values[k] <= 19 for k in ['ping_a', 'pong_a', 'ping_b', 'pong_b']),
            'missing or unbounded actual two-way controls')
    return values


def report(path, required):
    tree = ET.parse(path).getroot()
    cases = list(tree.iter('testcase'))
    require(len(cases) == len(required) and {c.get('name') for c in cases} == set(required),
            'exact required JUnit registry mismatch')
    require(not any(list(tree.iter(tag)) for tag in ['skipped', 'failure', 'error']),
            'required case skipped/failed/errored')
    return marker(next(c for c in cases if c.get('name') == 'network.native_udp'))


def run(args):
    source(args.source_sha)
    require(sys.platform in ['linux', 'darwin', 'win32'], 'unaccepted native host')
    recipe_path = ROOT / 'Tools/Hardening/NativeNetworkAcceptance.json'
    recipe = json.loads(recipe_path.read_text())
    build = args.build.resolve(strict=True)
    cache = {}
    for line in (build / 'CMakeCache.txt').read_text().splitlines():
        if line.startswith(('#', '//')) or '=' not in line or ':' not in line.split('=', 1)[0]:
            continue
        k, v = line.split('=', 1)
        cache[k.split(':', 1)[0]] = v
    require(Path(cache['CMAKE_HOME_DIRECTORY']).resolve() == ROOT, 'foreign configured source')
    require(cache['NEXORA_LINK_MODE'] == args.link_mode, 'wrong link mode')
    for k, v in recipe['cache'].items():
        require(cache.get(k) == v, 'missing native acceptance feature: ' + k)
    commands = json.loads((build / 'compile_commands.json').read_text())
    for name, flag in [('Memory.cpp', 'NEXORA_USE_MIMALLOC=1'),
                       ('DtlsSocket.cpp', 'NEXORA_NETWORK_OPENSSL_DTLS=1')]:
        selected = [s for s in commands if Path(s['file']).name == name]
        require(len(selected) == 1 and flag in selected[0]['command'], 'missing actual compiler backend flag')
    targets = subprocess.check_output(['cmake', '--build', str(build), '--target', 'help'], text=True)
    require(not any(t in targets for t in ['NexoraRHI', 'NexoraRenderer', 'NexoraRuntime',
            'NexoraWindow', 'NexoraPresentation', 'NexoraEditor', 'NexoraTwoD']), 'headless closure leaked')
    registry = json.loads(subprocess.check_output(['ctest', '--test-dir', str(build), '--show-only=json-v1'], text=True))
    actual = [t['name'] for t in registry['tests']]
    required = recipe['tests']
    require(all(actual.count(n) == 1 for n in required), 'missing/duplicate configured required case')
    native = next(t for t in registry['tests'] if t['name'] == 'network.native_udp')
    require(native['command'][1:] == ['--udp-unit'], 'native UDP command changed')
    binary = Path(native['command'][0]).resolve(strict=True)
    require(binary.is_relative_to(build), 'foreign configured native executable')
    if args.exe is not None:
        require(args.exe.resolve(strict=True) == binary, 'override differs from actual CTest executable')
    out = build / 'native-network-acceptance'
    out.mkdir(exist_ok=True)
    binary_sha = digest(binary)
    sdk_manifest = build / 'Engine/Network' / ('NativeDtlsSdk-' + cache['CMAKE_BUILD_TYPE'] + '.json')
    selected_sdk = json.loads(sdk_manifest.read_text())
    require(selected_sdk['configuration'] == cache['CMAKE_BUILD_TYPE'], 'foreign SDK configuration')
    (out / 'selected-sdk.json').write_text(json.dumps(selected_sdk, indent=2) + '\n')
    sdk = {}
    for key, field in [('OPENSSL_SSL_LIBRARY', 'ssl'), ('OPENSSL_CRYPTO_LIBRARY', 'crypto')]:
        path = Path(selected_sdk[field]).resolve(strict=True)
        sdk[key] = dict(file=path.name, bytes=path.stat().st_size, sha256=digest(path))
    sdk['openssl_header_sha256'] = digest(Path(selected_sdk['include']) / 'openssl/opensslv.h')
    sdk['resolution'] = 'selected_imported_targets'
    sdk['selected_sdk_sha256'] = digest(out / 'selected-sdk.json')
    windows_runtime = None
    if sys.platform == 'win32':
        windows_runtime = json.loads((out / 'windows-openssl-runtime.json').read_text(encoding='utf-8-sig'))
        files = windows_runtime['runtime_files']
        require(len(files) == 2 and any(n.startswith('libssl-3') for n in files) and
                any(n.startswith('libcrypto-3') for n in files), 'incomplete actual Windows runtime pair')
        require(windows_runtime['openssl_cli_version'].startswith('OpenSSL 3.'), 'wrong Windows OpenSSL CLI')
        runtime_bin = Path(selected_sdk['include']).parent / 'bin'
        for name, record in files.items():
            require(Path(name).name == name, 'invalid Windows runtime filename')
            path = (runtime_bin / name).resolve(strict=True)
            require(path.stat().st_size == record['bytes'] and digest(path) == record['sha256'],
                    'selected Windows SDK runtime identity changed')
    mi = build / '_deps/nexora_mimalloc-src'
    sdk['mimalloc_commit'] = subprocess.check_output(['git', '-C', str(mi), 'rev-parse', 'HEAD'], text=True).strip()
    sdk['mimalloc_tag_commit'] = subprocess.check_output(['git', '-C', str(mi), 'rev-list', '-n', '1', 'v2.1.9'], text=True).strip()
    require(sdk['mimalloc_commit'] == sdk['mimalloc_tag_commit'], 'wrong mimalloc source')
    sdk['mimalloc_header_sha256'] = digest(mi / 'include/mimalloc.h')
    (out / 'sdk.json').write_text(json.dumps(sdk, indent=2) + '\n')

    def execute(names, stem):
        xml = out / (stem + '.xml')
        expression = '^(' + '|'.join(re.escape(n) for n in names) + ')$'
        process = subprocess.run(['ctest', '--test-dir', str(build), '--output-on-failure',
                '--no-tests=error', '--parallel', '1', '-R', expression, '--output-junit', str(xml)],
                capture_output=True, text=True, timeout=600)
        (out / (stem + '.log')).write_text(process.stdout + process.stderr)
        print(process.stdout, end='', flush=True)
        require(process.returncode == 0, 'required native execution failed: ' + stem)
        return dict(xml_sha256=digest(xml), log_sha256=digest(out / (stem + '.log')), idle=report(xml, names))

    baseline = execute(required, 'tests')
    router_cases = {c.get('name'): c for c in ET.parse(out / 'tests.xml').getroot().iter('testcase')}
    router_markers = {
        'network.datagram_router': 'DATAGRAM_ROUTER_MODEL admission=1 budgets=1 empty_quota=1 bytes=1 fifo=1 ownership=1 reuse=1 send=1 closure=1 ipv6=1',
        'network.native_datagram_router': 'DATAGRAM_ROUTER_NATIVE groups=4 peers=12 udp=1 dtls=1 ipv6=1 one_port=1 unknown=1 sibling=1 parent_close=1',
        'network.datagram_router_process': 'DATAGRAM_ROUTER_PROCESS phases=2 clients=6 process_instances=8 one_port=1 actual_udp=1 actual_dtls=1 stdin_keys=1'}
    for name, proof in router_markers.items():
        require(proof in (router_cases[name].findtext('system-out') or ''), 'missing actual router proof: ' + name)
    repeats = [execute(['network.native_udp'], f'udp-repeat-{n:02}') for n in range(recipe['udp_repeats'])]
    probe = subprocess.run([str(binary), '--idle-unpaced-probe'], capture_output=True, text=True, check=True, timeout=45)
    require(not probe.stderr, 'unexpected diagnostic stderr')
    diagnostic = json.loads(probe.stdout)
    require(diagnostic['attempts'] == 50 and len(diagnostic['samples']) == 50, 'incomplete diagnostic experiment')
    for sample in diagnostic['samples']:
        require(0 <= sample['ticks'] <= 100 and sample['elapsed_us'] >= 0 and
                sample['closed'] == (sample['ticks'] < 100), 'invalid actual diagnostic measurement')
    diagnostic['diagnostic_only'] = True
    diagnostic['counted_as_native_test'] = False
    diagnostic['closed_attempts'] = sum(s['closed'] for s in diagnostic['samples'])
    (out / 'unpaced-probe.json').write_text(json.dumps(diagnostic, indent=2) + '\n')
    source(args.source_sha)
    require(digest(binary) == binary_sha, 'native binary changed during acceptance')
    summary = dict(schema_version=1, source_sha=args.source_sha, recipe_sha256=digest(recipe_path),
                   host=sys.platform, link_mode=args.link_mode, tests=required, baseline=baseline,
                   repeats=repeats, repeated_udp_executions=len(repeats), total_passed=len(required)+len(repeats),
                   skipped=0, failed=0, errors=0, status='passed_selected_current_source_profile',
                   binary_sha256=binary_sha, sdk=sdk, mimalloc_enabled=True, dtls_backend='OPENSSL',
                   native_command=native['command'], executable_registry_binding=True,
                   windows_openssl_runtime=windows_runtime,
                   datagram_router=dict(proofs=router_markers, source_hashes={p: digest(ROOT / p) for p in [
                       'Engine/Network/include/Nexora/Network/DatagramRouter.h',
                       'Engine/Network/src/DatagramRouter.cpp', 'Tests/Network/DatagramRouterTests.cpp',
                       'Tests/Network/DatagramRouterProcessTests.py']}),
                   headless=True, source_hashes={p: digest(ROOT / p) for p in [
                       'Tests/Network/NativeNetworkTests.cpp', 'Engine/Network/src/DatagramTransport.cpp',
                       'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp',
                       'Engine/Core/src/Memory.cpp']}, diagnostic=diagnostic,
                   physical_device_accepted=False, windows_accepted=sys.platform == 'win32', full_v2_accepted=False)
    (out / 'summary.json').write_text(json.dumps(summary, indent=2) + '\n')
    print('NATIVE_NETWORK_ACCEPTANCE host=' + sys.platform + ' baseline=' + str(len(required)) +
          ' repeats=' + str(len(repeats)) + ' passed=' + str(summary['total_passed']) +
          ' skips=0 mimalloc=1 openssl=1 headless=1 unpaced_closed=' + str(diagnostic['closed_attempts']))


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--exe', type=Path)
    p.add_argument('--source-sha', required=True)
    p.add_argument('--link-mode', choices=['Modular', 'Monolithic'], required=True)
    run(p.parse_args())
