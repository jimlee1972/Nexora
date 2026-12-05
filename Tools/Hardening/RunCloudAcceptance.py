"""Manual Action entry: exact-source configured registry, native CTest execution, strict no-skip JUnit."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]


def require(ok, message):
    if not ok:
        raise ValueError(message)


def source():
    subprocess.run(['git', '-C', str(ROOT), 'diff', 'HEAD', '--quiet', '--ignore-submodules=all'], check=True)
    return subprocess.check_output(['git', '-C', str(ROOT), 'rev-parse', 'HEAD'], text=True).strip()


def run(args):
    require(re.fullmatch('[0-9a-f]{40}', args.source_sha), 'immutable source SHA required')
    require(source() == args.source_sha, 'source changed before acceptance')
    recipe_path = ROOT / 'Tools/Hardening/CloudAcceptance.json'
    recipe = json.loads(recipe_path.read_text())
    expected = recipe['profiles'][args.profile]
    build = args.build.resolve(strict=True)
    cache = {}
    for line in (build / 'CMakeCache.txt').read_text().splitlines():
        if line.startswith(('#', '//')) or '=' not in line or ':' not in line.split('=', 1)[0]:
            continue
        key, value = line.split('=', 1)
        cache[key.split(':', 1)[0]] = value
    require(Path(cache['CMAKE_HOME_DIRECTORY']).resolve() == ROOT, 'foreign configured source tree')
    require(cache.get('NEXORA_LINK_MODE') == args.link_mode, 'configured native link mode mismatch')
    for key, value in expected['cache'].items():
        require(cache.get(key) == value, 'required backend/feature not enabled: ' + key)
    registry = json.loads(subprocess.check_output(['ctest', '--test-dir', str(build), '--show-only=json-v1'], text=True))
    actual = [test['name'] for test in registry['tests']]
    required = expected['tests']
    require(all(actual.count(name) == 1 for name in required), 'required test missing/duplicated in configured registry')
    output = build / 'cloud-acceptance'
    output.mkdir(exist_ok=True)
    report = output / (args.profile + '.xml')
    expression = '^(' + '|'.join(re.escape(name) for name in required) + ')$'
    process = subprocess.run(['ctest', '--test-dir', str(build), '--output-on-failure', '--no-tests=error',
                              '--parallel', '2', '-R', expression, '--output-junit', str(report)], timeout=2400)
    require(process.returncode == 0, 'selected native acceptance failed')
    tree = ET.parse(report).getroot()
    cases = list(tree.iter('testcase'))
    require(len(cases) == len(required) and {case.get('name') for case in cases} == set(required), 'JUnit test set mismatch')
    require(not any(list(tree.iter(tag)) for tag in ('skipped', 'failure', 'error')), 'required test skipped or failed')
    def proof(name, prefix):
        case = next(c for c in cases if c.get('name') == name)
        lines = [line for line in (case.findtext('system-out') or '').splitlines() if line.startswith(prefix + ' ')]
        require(len(lines) == 1, 'missing actual additive proof: ' + name)
        return {k:int(v) for k,v in (field.split('=',1) for field in lines[0].split()[1:])}
    require(any(c.get('name')=='network.v2_m5_headless_dependency' for c in cases), 'missing actual headless network dependency gate')
    message_model=proof('network.message_channel','NETWORK_MESSAGE_MODEL')
    require(message_model == {'actual_connection': 1, 'golden': 1, 'fragments71': 1, 'mtu': 1, 'pump32': 1, 'copied': 1, 'full_charge': 1, 'empty': 1, 'duplicates': 1, 'routing': 1, 'reconnect': 1, 'epoch': 1, 'ownership': 1}, 'incomplete actual reliable message model proof')
    message_limits=proof('network.message_channel_limits','NETWORK_MESSAGE_LIMITS')
    require(message_limits == {'framing': 1, 'gaps': 1, 'prefix_rollback': 1, 'bytes128k': 1, 'slots8': 1, 'empty': 1, 'timeout': 1, 'duplicates_no_renew': 1, 'clock': 1, 'epoch_max': 1, 'tx_backpressure': 1, 'constructor': 1}, 'incomplete actual reliable message limits proof')
    message_udp=proof('network.message_channel_udp','NETWORK_MESSAGE_NATIVE')
    require(message_udp == {'udp': 1, 'dtls': 0, 'actual_socket': 1, 'duplex': 1, 'large64k': 1, 'replication': 1, 'backpressure': 1, 'epoch2': 1, 'old_epoch': 1, 'loss': 1, 'empty': 1}, 'incomplete actual reliable message udp proof')
    message_udp_process=proof('network.message_channel_udp_process','NETWORK_MESSAGE_PROCESS')
    require(message_udp_process == {'udp': 1, 'dtls': 0, 'peers2': 1, 'duplex': 1, 'large64k': 1, 'replication': 1, 'backpressure': 1, 'epoch2': 1, 'old_epoch': 1, 'empty': 1}, 'incomplete actual reliable message udp_process proof')
    message_dtls=proof('network.message_channel_dtls','NETWORK_MESSAGE_NATIVE')
    require(message_dtls == {'udp': 0, 'dtls': 1, 'actual_socket': 1, 'duplex': 1, 'large64k': 1, 'replication': 1, 'backpressure': 1, 'epoch2': 1, 'old_epoch': 1, 'loss': 1, 'empty': 1}, 'incomplete actual reliable message dtls proof')
    message_dtls_process=proof('network.message_channel_dtls_process','NETWORK_MESSAGE_PROCESS')
    require(message_dtls_process == {'udp': 0, 'dtls': 1, 'peers2': 1, 'duplex': 1, 'large64k': 1, 'replication': 1, 'backpressure': 1, 'epoch2': 1, 'old_epoch': 1, 'empty': 1}, 'incomplete actual reliable message dtls_process proof')
    message_manifest_path=build/'Engine/Network/NativeDtlsSdk-Development.json'
    message_manifest_raw=message_manifest_path.read_bytes()
    message_manifest=json.loads(message_manifest_raw)
    require(message_manifest['configuration']=='Development', 'wrong configured network SDK identity')
    message_sdk={'manifest_sha256':hashlib.sha256(message_manifest_raw).hexdigest(),'files':{}}
    for label,path in [('ssl',Path(message_manifest['ssl'])),('crypto',Path(message_manifest['crypto'])),('header',Path(message_manifest['include'])/'openssl/opensslv.h')]:
        require(path.is_file() and 0<path.stat().st_size<128*1024*1024,'missing or unbounded configured network SDK file')
        raw=path.read_bytes()
        message_sdk['files'][label]={'path':str(path),'bytes':len(raw),'sha256':hashlib.sha256(raw).hexdigest()}
        if label=='header':(output/'message-channel-opensslv.h').write_bytes(raw)
    (output/'message-channel-sdk.json').write_text(json.dumps(message_sdk,indent=2)+'\n')
    print('NETWORK_MESSAGE_SDK '+json.dumps(message_sdk,sort_keys=True),flush=True)
    interpolation_proofs={}
    interpolation_proofs['graph']=proof('build.network_integration_profiles','REPLICATED_TRANSFORM_WORLD_PROFILES')
    require(interpolation_proofs['graph'] == {'graphs': 8, 'bridge_sources': 2, 'network_sources': 14, 'stripping': 1, 'no_reverse_dependencies': 1}, 'incomplete replicated interpolation graph proof')
    interpolation_proofs['model']=proof('runtime.v2_m6_replicated_interpolation','NETWORK_REPLICATED_INTERPOLATION_MODEL') if args.profile=='client' else None
    require(interpolation_proofs['model'] == ({'actual_world': 1, 'explicit_capture': 1, 'lerp': 1, 'slerp': 1, 'shortest_arc': 1, 'clamp': 1, 'latest_lifetime': 1, 'reentry': 1, 'mirror': 1, 'epoch': 1, 'owning': 1, 'no_authority_write': 1} if args.profile=='client' else None), 'incomplete replicated interpolation model proof')
    interpolation_proofs['limits']=proof('runtime.v2_m6_replicated_interpolation_limits','NETWORK_REPLICATED_INTERPOLATION_LIMITS') if args.profile=='client' else None
    require(interpolation_proofs['limits'] == ({'frames32': 1, 'eviction': 1, 'timestamps': 1, 'stale_source': 1, 'uint64_max': 1, 'epoch_clock': 1, 'allocation': 1, 'sample_failure': 1} if args.profile=='client' else None), 'incomplete replicated interpolation limits proof')
    interpolation_proofs['wire_process']=proof('runtime.v2_m6_replicated_interpolation_wire_process','NETWORK_REPLICATED_INTERPOLATION_PROCESS') if args.profile=='client' else None
    require(interpolation_proofs['wire_process'] == ({'independent_math': 1, 'separate_process': 1, 'actual_world': 1, 'lerp': 1, 'slerp': 1, 'clamp': 1, 'uint64_max': 1} if args.profile=='client' else None), 'incomplete replicated interpolation wire_process proof')
    interpolation_proofs['udp']=proof('runtime.v2_m6_replicated_interpolation_udp','NETWORK_REPLICATED_INTERPOLATION_NATIVE') if args.profile=='client' else None
    require(interpolation_proofs['udp'] == ({'udp': 1, 'dtls': 0, 'actual_socket': 1, 'duplex': 1, 'actual_world': 1, 'local_ids': 1, 'transforms': 1, 'typed_retry': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'loss': 1, 'capture': 1, 'latest_lifetime': 1, 'midpoint': 1, 'no_authority_write': 1} if args.profile=='client' else None), 'incomplete replicated interpolation udp proof')
    interpolation_proofs['udp_process']=proof('runtime.v2_m6_replicated_interpolation_udp_process','NETWORK_REPLICATED_INTERPOLATION_NATIVE_PROCESS') if args.profile=='client' else None
    require(interpolation_proofs['udp_process'] == ({'udp': 1, 'dtls': 0, 'peers2': 1, 'duplex': 1, 'actual_world': 1, 'local_ids': 1, 'transforms': 1, 'typed_retry': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'capture': 1, 'latest_lifetime': 1, 'midpoint': 1, 'no_authority_write': 1} if args.profile=='client' else None), 'incomplete replicated interpolation udp_process proof')
    interpolation_proofs['dtls']=proof('runtime.v2_m6_replicated_interpolation_dtls','NETWORK_REPLICATED_INTERPOLATION_NATIVE') if args.profile=='client' else None
    require(interpolation_proofs['dtls'] == ({'udp': 0, 'dtls': 1, 'actual_socket': 1, 'duplex': 1, 'actual_world': 1, 'local_ids': 1, 'transforms': 1, 'typed_retry': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'loss': 1, 'capture': 1, 'latest_lifetime': 1, 'midpoint': 1, 'no_authority_write': 1} if args.profile=='client' else None), 'incomplete replicated interpolation dtls proof')
    interpolation_proofs['dtls_process']=proof('runtime.v2_m6_replicated_interpolation_dtls_process','NETWORK_REPLICATED_INTERPOLATION_NATIVE_PROCESS') if args.profile=='client' else None
    require(interpolation_proofs['dtls_process'] == ({'udp': 0, 'dtls': 1, 'peers2': 1, 'duplex': 1, 'actual_world': 1, 'local_ids': 1, 'transforms': 1, 'typed_retry': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'capture': 1, 'latest_lifetime': 1, 'midpoint': 1, 'no_authority_write': 1} if args.profile=='client' else None), 'incomplete replicated interpolation dtls_process proof')
    replicated_world_proofs={}
    replicated_world_proofs['graph']=proof('build.network_integration_profiles','REPLICATED_TRANSFORM_WORLD_PROFILES')
    require(replicated_world_proofs['graph'] == {'graphs': 8, 'bridge_sources': 2, 'network_sources': 14, 'stripping': 1, 'no_reverse_dependencies': 1}, 'incomplete replicated Runtime World graph proof')
    replicated_world_proofs['model']=proof('runtime.v2_m6_replicated_world','NETWORK_REPLICATED_WORLD_MODEL') if args.profile=='client' else None
    require(replicated_world_proofs['model'] == ({'actual_world': 1, 'transforms': 1, 'normalization': 1, 'mirrored': 1, 'local_ids': 1, 'generation': 1, 'reentry': 1, 'typed_retry': 1, 'foreign': 1, 'epoch': 1, 'watermark': 1, 'owning': 1, 'alias': 1} if args.profile=='client' else None), 'incomplete replicated Runtime World model proof')
    replicated_world_proofs['limits']=proof('runtime.v2_m6_replicated_world_limits','NETWORK_REPLICATED_WORLD_LIMITS') if args.profile=='client' else None
    require(replicated_world_proofs['limits'] == ({'finite': 1, 'bounds': 1, 'typed_retry': 1, 'history': 1, 'rollback': 1, 'local_ids': 1, 'allocation': 1, 'preflight': 1, 'uint64_max': 1} if args.profile=='client' else None), 'incomplete replicated Runtime World limits proof')
    replicated_world_proofs['wire_process']=proof('runtime.v2_m6_replicated_world_wire_process','NETWORK_REPLICATED_WORLD_PROCESS') if args.profile=='client' else None
    require(replicated_world_proofs['wire_process'] == ({'independent_transform': 1, 'separate_process': 1, 'ieee754': 1, 'schema_hash': 1, 'normalization': 1, 'negative_zero': 1, 'invalid': 1} if args.profile=='client' else None), 'incomplete replicated Runtime World wire_process proof')
    replicated_world_proofs['udp']=proof('runtime.v2_m6_replicated_world_udp','NETWORK_REPLICATED_WORLD_NATIVE') if args.profile=='client' else None
    require(replicated_world_proofs['udp'] == ({'udp': 1, 'dtls': 0, 'actual_socket': 1, 'duplex': 1, 'actual_world': 1, 'local_ids': 1, 'transforms': 1, 'typed_retry': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'loss': 1} if args.profile=='client' else None), 'incomplete replicated Runtime World udp proof')
    replicated_world_proofs['udp_process']=proof('runtime.v2_m6_replicated_world_udp_process','NETWORK_REPLICATED_WORLD_NATIVE_PROCESS') if args.profile=='client' else None
    require(replicated_world_proofs['udp_process'] == ({'udp': 1, 'dtls': 0, 'peers2': 1, 'duplex': 1, 'actual_world': 1, 'local_ids': 1, 'transforms': 1, 'typed_retry': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1} if args.profile=='client' else None), 'incomplete replicated Runtime World udp_process proof')
    replicated_world_proofs['dtls']=proof('runtime.v2_m6_replicated_world_dtls','NETWORK_REPLICATED_WORLD_NATIVE') if args.profile=='client' else None
    require(replicated_world_proofs['dtls'] == ({'udp': 0, 'dtls': 1, 'actual_socket': 1, 'duplex': 1, 'actual_world': 1, 'local_ids': 1, 'transforms': 1, 'typed_retry': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'loss': 1} if args.profile=='client' else None), 'incomplete replicated Runtime World dtls proof')
    replicated_world_proofs['dtls_process']=proof('runtime.v2_m6_replicated_world_dtls_process','NETWORK_REPLICATED_WORLD_NATIVE_PROCESS') if args.profile=='client' else None
    require(replicated_world_proofs['dtls_process'] == ({'udp': 0, 'dtls': 1, 'peers2': 1, 'duplex': 1, 'actual_world': 1, 'local_ids': 1, 'transforms': 1, 'typed_retry': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1} if args.profile=='client' else None), 'incomplete replicated Runtime World dtls_process proof')
    entity_view_proofs={}
    entity_view_proofs['graph']=proof('build.network_integration_profiles','SNAPSHOT_STREAM_PROFILES')
    require(entity_view_proofs['graph'] == {'graphs': 8, 'sources': 14, 'source_stripping': 1, 'no_reverse_dependencies': 1}, 'incomplete actual generational entity view graph proof')
    entity_view_proofs['model']=proof('network.entity_view','NETWORK_ENTITY_VIEW_MODEL')
    require(entity_view_proofs['model'] == {'actual_codec': 1, 'canonical': 1, 'fields': 1, 'foreign': 1, 'copied': 1, 'atomic': 1, 'diffs': 1, 'generation': 1, 'reentry': 1, 'highwater': 1, 'stale': 1, 'epoch': 1, 'alias': 1}, 'incomplete actual generational entity view model proof')
    entity_view_proofs['limits']=proof('network.entity_view_limits','NETWORK_ENTITY_VIEW_LIMITS')
    require(entity_view_proofs['limits'] == {'bytes64k': 1, 'entities64': 1, 'history': 1, 'identities': 1, 'malformed': 1, 'schema': 1, 'cursor': 1, 'no_global': 1, 'preflight': 1, 'allocation_rollback': 1, 'uint64_max': 1}, 'incomplete actual generational entity view limits proof')
    entity_view_proofs['wire_process']=proof('network.entity_view_wire_process','NETWORK_ENTITY_VIEW_PROCESS')
    require(entity_view_proofs['wire_process'] == {'independent_bytes': 1, 'separate_process': 1, 'schema_hash': 1, 'canonical': 1, 'fields': 1, 'foreign': 1, 'malformed': 1, 'identities': 1, 'uint64_max': 1}, 'incomplete actual generational entity view wire_process proof')
    entity_view_proofs['udp']=proof('network.entity_view_udp','NETWORK_ENTITY_VIEW_NATIVE')
    require(entity_view_proofs['udp'] == {'udp': 1, 'dtls': 0, 'actual_socket': 1, 'duplex': 1, 'selected_fields': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'loss': 1}, 'incomplete actual generational entity view udp proof')
    entity_view_proofs['udp_process']=proof('network.entity_view_udp_process','NETWORK_ENTITY_VIEW_NATIVE_PROCESS')
    require(entity_view_proofs['udp_process'] == {'udp': 1, 'dtls': 0, 'peers2': 1, 'duplex': 1, 'selected_fields': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1}, 'incomplete actual generational entity view udp_process proof')
    entity_view_proofs['dtls']=proof('network.entity_view_dtls','NETWORK_ENTITY_VIEW_NATIVE')
    require(entity_view_proofs['dtls'] == {'udp': 0, 'dtls': 1, 'actual_socket': 1, 'duplex': 1, 'selected_fields': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'loss': 1}, 'incomplete actual generational entity view dtls proof')
    entity_view_proofs['dtls_process']=proof('network.entity_view_dtls_process','NETWORK_ENTITY_VIEW_NATIVE_PROCESS')
    require(entity_view_proofs['dtls_process'] == {'udp': 0, 'dtls': 1, 'peers2': 1, 'duplex': 1, 'selected_fields': 1, 'foreign': 1, 'generation': 1, 'stale_frame': 1, 'stale_entity': 1, 'reentry': 1, 'empty': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1}, 'incomplete actual generational entity view dtls_process proof')
    interest_proofs={}
    interest_proofs['graph']=proof('build.network_integration_profiles','SNAPSHOT_STREAM_PROFILES')
    require(interest_proofs['graph'] == {'graphs': 8, 'sources': 14, 'source_stripping': 1, 'no_reverse_dependencies': 1}, 'incomplete actual owned interest snapshot graph proof')
    interest_proofs['model']=proof('network.interest_snapshot','NETWORK_INTEREST_SNAPSHOT_MODEL')
    require(interest_proofs['model'] == {'actual_provider': 1, 'distance': 1, 'closed': 1, 'subscriptions': 1, 'ownership': 1, 'gates': 1, 'canonical': 1, 'copied': 1, 'independent': 1, 'atomic': 1, 'no_global': 1}, 'incomplete actual owned interest snapshot model proof')
    interest_proofs['limits']=proof('network.interest_snapshot_limits','NETWORK_INTEREST_SNAPSHOT_LIMITS')
    require(interest_proofs['limits'] == {'entities4096': 1, 'viewers64': 1, 'subscriptions64': 1, 'work64': 1, 'identities': 1, 'coordinates': 1, 'radius': 1, 'zero_work': 1, 'cursor_max': 1, 'unsigned_distance': 1, 'empty': 1}, 'incomplete actual owned interest snapshot limits proof')
    interest_proofs['process']=proof('network.interest_snapshot_process','NETWORK_INTEREST_SNAPSHOT_PROCESS')
    require(interest_proofs['process'] == {'independent': 1, 'separate_process': 1, 'bigint': 1, 'distance': 1, 'gates': 1, 'subscriptions': 1, 'ownership': 1, 'cursor': 1, 'work64': 1, 'canonical': 1}, 'incomplete actual owned interest snapshot process proof')
    interest_proofs['composition']=proof('network.interest_snapshot_composition','NETWORK_INTEREST_SNAPSHOT_COMPOSITION')
    require(interest_proofs['composition'] == {'actual_connection': 1, 'message': 1, 'stream': 1, 'scoped': 1, 'dirty': 1, 'reentry': 1, 'generation': 1, 'epoch': 1, 'no_global': 1}, 'incomplete actual owned interest snapshot composition proof')
    congestion_proofs={}
    congestion_proofs['graph']=proof('build.network_integration_profiles','SNAPSHOT_STREAM_PROFILES')
    require(congestion_proofs['graph'] == {'graphs': 8, 'sources': 14, 'source_stripping': 1, 'no_reverse_dependencies': 1}, 'incomplete actual adaptive datagram graph proof')
    congestion_proofs['model']=proof('network.datagram_congestion','NETWORK_DATAGRAM_CONGESTION_MODEL')
    require(congestion_proofs['model'] == {'actual_transport': 1, 'window': 1, 'rtt': 1, 'fixed_point': 1, 'additive': 1, 'karn': 1, 'oldest': 1, 'selective_ack': 1, 'backoff': 1, 'recovery': 1, 'unreliable': 1, 'legacy': 1, 'golden': 1}, 'incomplete actual adaptive datagram model proof')
    congestion_proofs['limits']=proof('network.datagram_congestion_limits','NETWORK_DATAGRAM_CONGESTION_LIMITS')
    require(congestion_proofs['limits'] == {'bounds': 1, 'ownership': 1, 'window64': 1, 'drain': 1, 'blocked': 1, 'unsent_ack': 1, 'malformed': 1, 'pacing': 1, 'granularity': 1, 'uint64_max': 1, 'close': 1}, 'incomplete actual adaptive datagram limits proof')
    congestion_proofs['wire_process']=proof('network.datagram_congestion_wire_process','NETWORK_DATAGRAM_CONGESTION_PROCESS')
    require(congestion_proofs['wire_process'] == {'independent_trace': 1, 'separate_process': 1, 'rational': 1, 'bigint': 1, 'rtt': 1, 'karn': 1, 'selective_ack': 1, 'backoff': 1, 'recovery': 1, 'uint64_max': 1, 'bounds': 1}, 'incomplete actual adaptive datagram wire_process proof')
    congestion_proofs['udp']=proof('network.datagram_congestion_udp','NETWORK_DATAGRAM_CONGESTION_NATIVE')
    require(congestion_proofs['udp'] == {'udp': 1, 'dtls': 0, 'actual_socket': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'data_rate': 1, 'burst2048': 1, 'interval_oracle': 1, 'loss': 1, 'window4': 1, 'rtt': 1, 'oldest': 1, 'karn': 1}, 'incomplete actual adaptive datagram udp proof')
    congestion_proofs['udp_process']=proof('network.datagram_congestion_udp_process','NETWORK_DATAGRAM_CONGESTION_NATIVE_PROCESS')
    require(congestion_proofs['udp_process'] == {'udp': 1, 'dtls': 0, 'peers2': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'data_rate': 1, 'burst2048': 1, 'interval_oracle': 1, 'window4': 1, 'rtt': 1, 'oldest': 1}, 'incomplete actual adaptive datagram udp_process proof')
    congestion_proofs['dtls']=proof('network.datagram_congestion_dtls','NETWORK_DATAGRAM_CONGESTION_NATIVE')
    require(congestion_proofs['dtls'] == {'udp': 0, 'dtls': 1, 'actual_socket': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'data_rate': 1, 'burst2048': 1, 'interval_oracle': 1, 'loss': 1, 'window4': 1, 'rtt': 1, 'oldest': 1, 'karn': 1}, 'incomplete actual adaptive datagram dtls proof')
    congestion_proofs['dtls_process']=proof('network.datagram_congestion_dtls_process','NETWORK_DATAGRAM_CONGESTION_NATIVE_PROCESS')
    require(congestion_proofs['dtls_process'] == {'udp': 0, 'dtls': 1, 'peers2': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'data_rate': 1, 'burst2048': 1, 'interval_oracle': 1, 'window4': 1, 'rtt': 1, 'oldest': 1}, 'incomplete actual adaptive datagram dtls_process proof')
    pacing_proofs={}
    pacing_proofs['graph']=proof('build.network_integration_profiles','SNAPSHOT_STREAM_PROFILES')
    require(pacing_proofs['graph'] == {'graphs': 8, 'sources': 14, 'source_stripping': 1, 'no_reverse_dependencies': 1}, 'incomplete actual datagram data pacing graph proof')
    pacing_proofs['model']=proof('network.datagram_pacing','NETWORK_DATAGRAM_PACING_MODEL')
    require(pacing_proofs['model'] == {'actual_transport': 1, 'golden': 1, 'disabled': 1, 'burst': 1, 'fifo': 1, 'fractional': 1, 'retransmit': 1, 'blocked': 1, 'attempts': 1, 'ack': 1, 'heartbeat': 1, 'close': 1}, 'incomplete actual datagram data pacing model proof')
    pacing_proofs['limits']=proof('network.datagram_pacing_limits','NETWORK_DATAGRAM_PACING_LIMITS')
    require(pacing_proofs['limits'] == {'bounds': 1, 'socket_ownership': 1, 'rate16m': 1, 'burst1m': 1, 'minimum': 1, 'clock': 1, 'readiness': 1, 'idle_cap': 1, 'uint64_max': 1, 'work_budget': 1}, 'incomplete actual datagram data pacing limits proof')
    pacing_proofs['wire_process']=proof('network.datagram_pacing_wire_process','NETWORK_DATAGRAM_PACING_PROCESS')
    require(pacing_proofs['wire_process'] == {'independent_schedule': 1, 'separate_process': 1, 'bigint': 1, 'fractional': 1, 'blocked': 1, 'idle': 1, 'uint64_max': 1, 'bounds': 1}, 'incomplete actual datagram data pacing wire_process proof')
    pacing_proofs['udp']=proof('network.datagram_pacing_udp','NETWORK_DATAGRAM_PACING_NATIVE')
    require(pacing_proofs['udp'] == {'udp': 1, 'dtls': 0, 'actual_socket': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'data_rate': 1, 'burst2048': 1, 'interval_oracle': 1, 'loss': 1}, 'incomplete actual datagram data pacing udp proof')
    pacing_proofs['udp_process']=proof('network.datagram_pacing_udp_process','NETWORK_DATAGRAM_PACING_NATIVE_PROCESS')
    require(pacing_proofs['udp_process'] == {'udp': 1, 'dtls': 0, 'peers2': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'data_rate': 1, 'burst2048': 1, 'interval_oracle': 1}, 'incomplete actual datagram data pacing udp_process proof')
    pacing_proofs['dtls']=proof('network.datagram_pacing_dtls','NETWORK_DATAGRAM_PACING_NATIVE')
    require(pacing_proofs['dtls'] == {'udp': 0, 'dtls': 1, 'actual_socket': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'data_rate': 1, 'burst2048': 1, 'interval_oracle': 1, 'loss': 1}, 'incomplete actual datagram data pacing dtls proof')
    pacing_proofs['dtls_process']=proof('network.datagram_pacing_dtls_process','NETWORK_DATAGRAM_PACING_NATIVE_PROCESS')
    require(pacing_proofs['dtls_process'] == {'udp': 0, 'dtls': 1, 'peers2': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'data_rate': 1, 'burst2048': 1, 'interval_oracle': 1}, 'incomplete actual datagram data pacing dtls_process proof')
    stream_proofs={}
    stream_proofs['graph']=proof('build.network_integration_profiles','SNAPSHOT_STREAM_PROFILES')
    require(stream_proofs['graph'] == {'graphs': 8, 'sources': 14, 'source_stripping': 1, 'no_reverse_dependencies': 1}, 'incomplete actual snapshot stream graph proof')
    stream_proofs['model']=proof('network.snapshot_stream','NETWORK_SNAPSHOT_STREAM_MODEL')
    require(stream_proofs['model'] == {'actual_channel': 1, 'golden': 1, 'no_early_ack': 1, 'sparse': 1, 'foreign': 1, 'eviction': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'ownership': 1, 'duplex': 1, 'epoch2': 1}, 'incomplete actual snapshot stream model proof')
    stream_proofs['limits']=proof('network.snapshot_stream_limits','NETWORK_SNAPSHOT_STREAM_LIMITS')
    require(stream_proofs['limits'] == {'slots8': 1, 'bytes128k': 1, 'fields256': 1, 'schema_copy': 1, 'controls': 1, 'retired': 1, 'required': 1, 'input_bounds': 1, 'ready_retry': 1, 'ack_backpressure': 1, 'transactional': 1, 'allocation_rollback': 1, 'constructor': 1, 'id_max': 1}, 'incomplete actual snapshot stream limits proof')
    stream_proofs['wire_process']=proof('network.snapshot_stream_wire_process','NETWORK_SNAPSHOT_STREAM_PROCESS')
    require(stream_proofs['wire_process'] == {'independent_bytes': 1, 'separate_process': 1, 'actual_owner': 1, 'ack': 1, 'request': 1, 'pending8': 1, 'retired': 1, 'malformed': 1}, 'incomplete actual snapshot stream wire_process proof')
    stream_proofs['udp']=proof('network.snapshot_stream_udp','NETWORK_SNAPSHOT_STREAM_NATIVE')
    require(stream_proofs['udp'] == {'udp': 1, 'dtls': 0, 'actual_socket': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'loss': 1}, 'incomplete actual snapshot stream udp proof')
    stream_proofs['udp_process']=proof('network.snapshot_stream_udp_process','NETWORK_SNAPSHOT_STREAM_NATIVE_PROCESS')
    require(stream_proofs['udp_process'] == {'udp': 1, 'dtls': 0, 'peers2': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1}, 'incomplete actual snapshot stream udp_process proof')
    stream_proofs['dtls']=proof('network.snapshot_stream_dtls','NETWORK_SNAPSHOT_STREAM_NATIVE')
    require(stream_proofs['dtls'] == {'udp': 0, 'dtls': 1, 'actual_socket': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'loss': 1}, 'incomplete actual snapshot stream dtls proof')
    stream_proofs['dtls_process']=proof('network.snapshot_stream_dtls_process','NETWORK_SNAPSHOT_STREAM_NATIVE_PROCESS')
    require(stream_proofs['dtls_process'] == {'udp': 0, 'dtls': 1, 'peers2': 1, 'duplex': 1, 'acked_baseline': 1, 'sparse': 1, 'foreign': 1, 'baseline_missing': 1, 'full_request': 1, 'recovery': 1, 'abandon': 1, 'late_ack': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1}, 'incomplete actual snapshot stream dtls_process proof')
    delta_proofs={}
    delta_proofs['model']=proof('network.delta_packet','NETWORK_DELTA_MODEL')
    require(delta_proofs['model'] == {'legacy_bytes': 1, 'golden': 1, 'schema_identity': 1, 'unknown_changes': 1, 'unknown_order': 1, 'sparse': 1, 'ownership': 1, 'alias': 1, 'baseline_missing': 1, 'full_recovery': 1, 'large': 1}, 'incomplete actual bounded delta model proof')
    delta_proofs['limits']=proof('network.delta_packet_limits','NETWORK_DELTA_LIMITS')
    require(delta_proofs['limits'] == {'framing': 1, 'flags': 1, 'schema': 1, 'identities': 1, 'required': 1, 'padding': 1, 'truncation': 1, 'transactional': 1, 'bytes65536': 1, 'fields256': 1, 'limits': 1}, 'incomplete actual bounded delta limits proof')
    delta_proofs['wire_process']=proof('network.delta_packet_wire_process','NETWORK_DELTA_PROCESS')
    require(delta_proofs['wire_process'] == {'independent_bytes': 1, 'separate_process': 1, 'legacy': 1, 'full': 1, 'delta': 1, 'foreign': 1, 'malformed': 1, 'identities': 1}, 'incomplete actual bounded delta wire_process proof')
    delta_proofs['udp']=proof('network.delta_packet_udp','NETWORK_DELTA_NATIVE')
    require(delta_proofs['udp'] == {'udp': 1, 'actual_socket': 1, 'duplex': 1, 'full': 1, 'sparse': 1, 'unknown': 1, 'baseline_missing': 1, 'recovery': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'loss': 1, 'dtls': 0}, 'incomplete actual bounded delta udp proof')
    delta_proofs['dtls']=proof('network.delta_packet_dtls','NETWORK_DELTA_NATIVE')
    require(delta_proofs['dtls'] == {'dtls': 1, 'actual_socket': 1, 'duplex': 1, 'full': 1, 'sparse': 1, 'unknown': 1, 'baseline_missing': 1, 'recovery': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'loss': 1, 'udp': 0}, 'incomplete actual bounded delta dtls proof')
    delta_proofs['udp_process']=proof('network.delta_packet_udp_process','NETWORK_DELTA_NATIVE_PROCESS')
    require(delta_proofs['udp_process'] == {'udp': 1, 'peers2': 1, 'duplex': 1, 'full': 1, 'sparse': 1, 'unknown': 1, 'baseline_missing': 1, 'recovery': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'dtls': 0}, 'incomplete actual bounded delta udp_process proof')
    delta_proofs['dtls_process']=proof('network.delta_packet_dtls_process','NETWORK_DELTA_NATIVE_PROCESS')
    require(delta_proofs['dtls_process'] == {'dtls': 1, 'peers2': 1, 'duplex': 1, 'full': 1, 'sparse': 1, 'unknown': 1, 'baseline_missing': 1, 'recovery': 1, 'epoch2': 1, 'backpressure': 1, 'old_epoch': 1, 'udp': 0}, 'incomplete actual bounded delta dtls_process proof')
    additive_graph = proof('build.animation_profiles', 'ANIMATION_ADDITIVE_PROFILES')
    require(additive_graph == {'graphs':8,'sources':9,'foundation_only':1,'stripping':1}, 'incomplete actual nine-source Animation graph evidence')
    additive_model = additive_character = None
    if args.profile == 'client':
        additive_model = proof('animation.v2_m8_additive_pose_layers', 'ADDITIVE_POSE')
        require(all(additive_model.get(k) == 1 for k in ['layers16','joints512','samples1048576','matrix_oracle1024',
                'masks','order','principal_pi','compensated','scale_bounds','ownership','transactional']), 'incomplete actual additive CPU matrix/ownership/bounds proof')
        additive_character = proof('runtime.v2_m8_additive_pose_layers', 'ADDITIVE_CHARACTER')
        require(all(additive_character.get(k) == 1 for k in ['palette','actual_motor','root_once','inertia_interrupt',
                'streaming_hold','rollback','same_tick','replay360']), 'incomplete actual additive character/motor/history proof')
    motion_bake_graph = proof('build.motion_matching_profiles','MOTION_FEATURE_PROFILES')
    require(motion_bake_graph == {'graphs': 10, 'sources': 2, 'no_reverse_edges': 1, 'stripping': 1}, 'incomplete actual two-source optional feature-bake graph proof')
    motion_bake = motion_bake_limits = motion_bake_character = None
    if args.profile == 'client':
        motion_bake = proof('animation.v2_m8_motion_feature_bake','MOTION_FEATURE_BAKE')
        require(motion_bake == {'analytic': 1, 'hierarchy': 1, 'query_origin': 1, 'float_time': 1, 'canonical': 1, 'ownership': 1, 'tags': 1, 'loops': 1, 'nonloops': 1, 'one_frame': 1}, 'incomplete actual motion-feature model proof')
        motion_bake_limits = proof('animation.v2_m8_motion_feature_bake_limits','MOTION_FEATURE_BAKE_LIMITS')
        require(motion_bake_limits == {'samples65536': 1, 'joints32': 1, 'horizons16': 1, 'work_quota': 1, 'invalid_schema': 1, 'invalid_assets': 1, 'rollback': 1, 'overflow': 1, 'move': 1, 'clips32': 1}, 'incomplete actual motion-feature limits proof')
        motion_bake_character = proof('runtime.v2_m8_motion_feature_character','MOTION_FEATURE_CHARACTER')
        require(motion_bake_character == {'analytic_table': 1, 'matching': 1, 'replay2048': 1, 'actual_motor': 1, 'root_once': 1, 'events': 1, 'history': 1, 'streaming_hold': 1, 'collision': 1, 'no_error_replay': 1, 'source_lifetime': 1, 'query_rollback': 1, 'motor_rollback': 1, 'same_tick': 1}, 'incomplete actual motion-feature character proof')
    packet_model = packet_limits = packet_process = packet_character = None
    if args.profile == 'client':
        packet_model = proof('animation.v2_m8_motion_feature_packet','MOTION_FEATURE_PACKET')
        require(packet_model == {'codec': 1, 'canonical': 1, 'source_order': 1, 'rig': 1, 'poses': 1, 'root': 1, 'duration': 1, 'loops': 1, 'events': 1, 'bind_rollback': 1, 'ownership': 1, 'loaded_work0': 1}, 'incomplete actual motion feature packet model proof')
        packet_limits = proof('animation.v2_m8_motion_feature_packet_limits','MOTION_FEATURE_PACKET_LIMITS')
        require(packet_limits == {'truncated': 1, 'crc': 1, 'header': 1, 'semantic': 1, 'quotas': 1, 'samples65536': 1, 'source_admission': 1, 'rollback': 1, 'move': 1, 'provenance': 1}, 'incomplete actual motion feature packet limits proof')
        packet_process = proof('animation.v2_m8_motion_feature_packet_process','MOTION_FEATURE_PACKET_PROCESS')
        require(packet_process == {'separate_process': 1, 'filesystem': 1, 'independent_bytes': 1, 'python_crc': 1, 'table_fnv': 1, 'poses_fnv': 1, 'root_fnv': 1, 'loaded_work0': 1, 'corruption_refused': 1}, 'incomplete actual motion feature packet process proof')
        packet_character = proof('runtime.v2_m8_motion_feature_packet_character','MOTION_FEATURE_PACKET_CHARACTER')
        require(packet_character == {'analytic_table': 1, 'matching': 1, 'replay2048': 1, 'actual_motor': 1, 'root_once': 1, 'events': 1, 'history': 1, 'streaming_hold': 1, 'collision': 1, 'no_error_replay': 1, 'source_lifetime': 1, 'query_rollback': 1, 'motor_rollback': 1, 'same_tick': 1}, 'incomplete actual motion feature packet character proof')
    observer_model = observer_limits = observer_character = None
    if args.profile == 'client':
        observer_model = proof('animation.v2_m8_motion_feature_observer','MOTION_FEATURE_OBSERVER')
        require(observer_model == {'hierarchy': 1, 'scale_rotation': 1, 'root_origin': 1, 'cadence1024': 1, 'bootstrap': 1, 'zero_time': 1, 'query_view': 1, 'ownership': 1, 'clone': 1, 'reset_tick': 1}, 'incomplete actual motion feature observer model proof')
        observer_limits = proof('animation.v2_m8_motion_feature_observer_limits','MOTION_FEATURE_OBSERVER_LIMITS')
        require(observer_limits == {'rig512': 1, 'joints32': 1, 'horizons16': 1, 'features240': 1, 'source_generation': 1, 'intervals': 1, 'malformed': 1, 'overflow': 1, 'rollback': 1, 'same_tick': 1}, 'incomplete actual motion feature observer limits proof')
        observer_character = proof('runtime.v2_m8_motion_feature_observer_character','MOTION_FEATURE_OBSERVER_CHARACTER')
        require(observer_character == {'analytic_table': 1, 'matching': 1, 'replay2048': 1, 'actual_motor': 1, 'root_once': 1, 'events': 1, 'history': 1, 'streaming_hold': 1, 'collision': 1, 'no_error_replay': 1, 'source_lifetime': 1, 'query_rollback': 1, 'motor_rollback': 1, 'same_tick': 1, 'observed_feedback': 1, 'staged_query_rollback': 1}, 'incomplete actual motion feature observer character proof')
    observed_graph = proof('build.motion_matching_integration_profiles','MOTION_MATCHING_CHARACTER_PROFILES')
    require(observed_graph == {'graphs':12,'source_stripping':1,'no_reverse_dependencies':1}, 'incomplete actual observed character optional/stripping graph proof')
    observed_replay = observed_limits = None
    if args.profile == 'client':
        observed_replay = proof('runtime.v2_m8_observed_character','MOTION_OBSERVED_CHARACTER')
        require(observed_replay == {'replay2048': 1, 'independent_queries': 1, 'single_owner': 1, 'loaded_sources': 1, 'root_once': 1, 'events_history': 1, 'holds': 1, 'zero_time': 1, 'collision': 1, 'no_error_replay': 1, 'clone': 1, 'raw_clone': 1, 'ownership': 1}, 'incomplete actual owned observed character replay proof')
        observed_limits = proof('runtime.v2_m8_observed_character_limits','MOTION_OBSERVED_CHARACTER_LIMITS')
        require(observed_limits == {'seed': 1, 'source_generation': 1, 'config_intervals': 1, 'malformed': 1, 'no_candidate': 1, 'motor_rollback': 1, 'quota_rollback': 1, 'same_tick': 1, 'reset_fence': 1, 'clone_fence': 1, 'joints512': 1}, 'incomplete actual owned observed character limits proof')
    media_av_graph = proof('build.media_decoder_profiles','MEDIA_AV_PROFILES')
    require(media_av_graph == {'graphs':10,'sources':3,'no_reverse_dependencies':1,'stripping':1}, 'incomplete actual three-source muxed AV graph proof')
    media_av_cpu = media_av_limits = media_av_jobs = media_av_http = None
    if args.profile == 'client':
        media_av_cpu = proof('media_decoder.av_cpu','MEDIA_AV_CPU')
        require(media_av_cpu == {'actual_mux': 1, 'orders2': 1, 'offsets2': 1, 'native_pts': 1, 'rgba_cli': 1, 'pcm_cli': 1, 'b_drain': 1, 'tickets': 1, 'ownership': 1, 'legacy_strict': 1, 'combined_exact': 1, 'large_clock': 1}, 'incomplete actual muxed AV cpu proof')
        media_av_limits = proof('media_decoder.av_limits','MEDIA_AV_LIMITS')
        require(media_av_limits == {'metadata': 1, 'framing': 1, 'video_capacity': 1, 'audio_capacity': 1, 'combined': 1, 'late_audio_failure': 1, 'pixel_profile': 1, 'shared_timing': 1, 'cancellation': 1, 'no_partial': 1, 'constructor': 1}, 'incomplete actual muxed AV limits proof')
        media_av_jobs = proof('media_decoder.av_jobs','MEDIA_AV_JOBS')
        require(media_av_jobs == {'actual_core': 1, 'copied_input': 1, 'work1': 1, 'epoch': 1, 'charged_cancel': 1, 'complete_cancel': 1, 'ready': 1, 'reset_fence': 1, 'ownership': 1, 'teardown': 1, 'atomic_failure': 1, 'stopped_retry': 1}, 'incomplete actual muxed AV jobs proof')
        media_av_http = proof('media_decoder.av_http_player_mixer','MEDIA_AV_HTTP')
        require(media_av_http == {'actual_http': 1, 'paired_worker': 1, 'offsets2': 1, 'pcm_clock': 1, 'actual_mixer': 1, 'actual_player': 1, 'backpressure': 1, 'sample_reference': 1, 'seek_epoch': 1, 'no_device': 1}, 'incomplete actual muxed AV http proof')
    auxiliary_fade_graph = proof('build.audio_playback_profiles','AUDIO_AUXILIARY_PROFILES')
    require(auxiliary_fade_graph == {'graphs':9,'sources':9,'core_jobs':1,'no_reverse_edges':1,'stripping':1}, 'incomplete actual auxiliary fade optional/stripping graph proof')
    auxiliary_fade_signal = auxiliary_fade_limits = auxiliary_fade_runtime = None
    if args.profile == 'client':
        auxiliary_fade_signal = proof('audio_playback.auxiliary_fade_signal','AUDIO_AUXILIARY_FADE_SIGNAL')
        require(auxiliary_fade_signal == {'slots4': 1, 'scalar': 1, 'partitions': 1, 'silence': 1, 'normalized': 1, 'master_order': 1, 'no_allocation': 1, 'deferred_retirement': 1, 'fixed_buffers': 1}, 'incomplete actual auxiliary fade signal proof')
        auxiliary_fade_limits = proof('audio_playback.auxiliary_fade_limits','AUDIO_AUXILIARY_FADE_LIMITS')
        require(auxiliary_fade_limits == {'metadata': 1, 'busy': 1, 'owner_rate': 1, 'pointer': 1, 'no_consume': 1, 'pause_mute': 1, 'max_frames': 1, 'immediate': 1, 'reset_clear': 1, 'independent': 1, 'peak_nodes': 1, 'peak_scratch': 1, 'peak_delay': 1, 'peak_ir': 1, 'quota_retry': 1}, 'incomplete actual auxiliary fade limits proof')
        auxiliary_fade_runtime = proof('audio_playback.auxiliary_fade_runtime','AUDIO_AUXILIARY_FADE_RUNTIME')
        require(auxiliary_fade_runtime == {'core_vfs_ir': 1, 'unmount': 1, 'warm_tail': 1, 'source_retired': 1, 'consumed_failure': 1, 'no_replay': 1, 'reopen': 1, 'completed_retirement': 1, 'ready_retry': 1, 'queue_fade': 1, 'no_apply_allocation': 1, 'failed_completion': 1}, 'incomplete actual auxiliary fade runtime proof')
    authority_graph = proof('build.network_integration_profiles','CHARACTER_AUTHORITY_PROFILES')
    require(authority_graph == {'graphs':8,'source_stripping':1,'no_reverse_dependencies':1}, 'incomplete actual authority optional/source-stripping graph proof')
    authority_model = authority_limits = authority_udp = authority_dtls = None
    if args.profile == 'client':
        authority_model = proof('runtime.v2_m6_character_authority','CHARACTER_AUTHORITY')
        require(authority_model == {'replay2048': 1, 'raw_motor': 1, 'collision': 1, 'jump': 1, 'stance': 1, 'streaming': 1, 'pending_replay': 1, 'wire': 1, 'initial_idle': 1, 'same_ack': 1, 'host_tick': 1, 'duplicate_gap': 1, 'ownership': 1}, 'incomplete actual character authority model proof')
        authority_limits = proof('runtime.v2_m6_character_authority_limits','CHARACTER_AUTHORITY_LIMITS')
        require(authority_limits == {'unbound': 1, 'configuration': 1, 'epoch': 1, 'contiguous': 1, 'tick_fence': 1, 'revision': 1, 'malformed': 1, 'fixed_step': 1, 'motor_rollback': 1, 'same_tick': 1, 'holds': 1, 'copy': 1, 'max_identity': 1}, 'incomplete actual character authority limits proof')
        authority_udp = proof('runtime.v2_m6_character_prediction_udp','CHARACTER_AUTHORITY_NATIVE')
        require(authority_udp == {'udp': 1, 'dtls': 0, 'contiguous': 1, 'duplicate': 1, 'gap': 1, 'atomic': 1, 'same_tick': 1, 'correction': 1, 'convergence': 1}, 'incomplete actual character authority udp proof')
        authority_dtls = proof('runtime.v2_m6_character_prediction_dtls','CHARACTER_AUTHORITY_NATIVE')
        require(authority_dtls == {'udp': 0, 'dtls': 1, 'contiguous': 1, 'duplicate': 1, 'gap': 1, 'atomic': 1, 'same_tick': 1, 'correction': 1, 'convergence': 1}, 'incomplete actual character authority dtls proof')
    revisions_graph = proof('build.ai_navigation_profiles','AI_NAVIGATION_PROFILES')
    require(revisions_graph == {'graphs':8,'source_stripping':1,'no_reverse_dependencies':1}, 'incomplete actual revision navigation optional/stripping graph proof')
    revisions_model = revisions_limits = None
    if args.profile == 'client':
        revisions_model = proof('runtime.v2_m7_navmesh_revisions','NAVMESH_REVISIONS')
        require(revisions_model == {'files': 1, 'core_jobs': 1, 'immediate_mask': 1, 'bounded_retirement': 1, 'query_epoch': 1, 'actual_follower': 1, 'new_geometry': 1, 'running_cancel': 1, 'complete_cancel': 1, 'latest_wins': 1, 'late_suppressed': 1, 'overlay': 1, 'metrics_snapshot': 1}, 'incomplete actual NavMesh revision model proof')
        revisions_limits = proof('runtime.v2_m7_navmesh_revision_limits','NAVMESH_REVISION_LIMITS')
        require(revisions_limits == {'atomic_batch': 1, 'immutable_mapping': 1, 'monotonic': 1, 'unbound': 1, 'failed_retry': 1, 'new_failure_epoch': 1, 'demand': 1, 'bindings256': 1, 'residents32': 1, 'work8': 1, 'frame_budget': 1, 'deferred_mask': 1, 'max_revision': 1}, 'incomplete actual NavMesh revision limits proof')
    compressed_root = compressed_root_character = None
    if args.profile == 'client':
        compressed_root = proof('animation.v2_m8_compressed_root_translation', 'ANIMATION_COMPRESSED_ROOT')
        require(compressed_root == {'keys4096': 1, 'one_frame': 1, 'joint_zero': 1, 'quantized': 1, 'loops': 1, 'ownership': 1, 'rollback': 1, 'overflow': 1, 'replay2048': 1, 'max_samples': 1, 'warp_consumer': 1}, 'incomplete actual compressed root extraction/reference/limits proof')
        compressed_root_character = proof('runtime.v2_m8_compressed_root_character', 'CHARACTER_COMPRESSED_ROOT')
        require(compressed_root_character == {'replay2048': 1, 'extracted': 1, 'actual_motor': 1, 'root_once': 1, 'yaw': 1, 'events': 1, 'interruption': 1, 'streaming_hold': 1, 'collision': 1, 'ownership': 1, 'clone': 1, 'rollback': 1, 'same_tick': 1, 'seek': 1, 'one_frame': 1, 'default_off': 1, 'state_machine': 1}, 'incomplete actual compressed-root character motor/history/failure proof')
    authored_graph=proof('build.animation_profiles','ANIMATION_AUTHORED_PROFILES')
    require(authored_graph == {'graphs':8,'animation_sources':9,'bridge_sources':3,'foundation_only':1,'no_reverse_edges':1,'stripping':1}, 'incomplete authored player graph/source/stripping proof')
    authored_player=authored_limits=None
    if args.profile == 'client':
        authored_player=proof('runtime.v2_m8_authored_character_player','AUTHORED_CHARACTER')
        require(all(authored_player.get(k)==1 for k in ['compressed','quintic','interruption','actual_motor','root_once','events',
                'streaming_hold','seek_reset','rollback','same_tick','replay1024','full_trs']), 'incomplete actual authored character/palette/motor/event proof')
        authored_limits=proof('runtime.v2_m8_authored_character_limits','AUTHORED_CHARACTER_LIMITS')
        require(all(authored_limits.get(k)==1 for k in ['clips64','joints512','samples1048576','event_keys65536','metadata',
                'ownership','clone','move','generation','transactional']), 'incomplete owning authored catalog capacity/refusal proof')
    state_graph=proof('build.animation_profiles','ANIMATION_STATE_PROFILES')
    require(state_graph == {'graphs':8,'animation_sources':9,'bridge_sources':3,'foundation_only':1,'no_reverse_edges':1,'stripping':1}, 'incomplete typed state machine graph/source proof')
    state_model=state_limits=state_policy=None
    if args.profile == 'client':
        state_model=proof('runtime.v2_m8_animation_state_machine','ANIMATION_STATE')
        require(all(state_model.get(k)==1 for k in ['typed','int64','priority','conditions','trigger_commit','boundary','reentry',
                'hold_reset','actual_motor','rollback','same_tick','replay1024']), 'incomplete actual typed state/trigger/motor/replay proof')
        state_limits=proof('runtime.v2_m8_animation_state_limits','ANIMATION_STATE_LIMITS')
        require(all(state_limits.get(k)==1 for k in ['states64','params64','transitions256','conditions8','metadata','ownership',
                'clone','generation','priorities','transactional']), 'incomplete state program ownership/capacity proof')
        state_policy=proof('runtime.v2_m8_animation_transition_policy','ANIMATION_TRANSITION_POLICY')
        require(all(state_policy.get(k)==1 for k in ['global','ordering','reentry','normalized','loop_wrap','nonloop_clamp',
                'boundary_hold','metadata','rollback_layers','same_tick','replay1024']), 'incomplete actual transition policy proof')
    sync_graph=proof('build.animation_profiles','ANIMATION_SYNC_PROFILES')
    require(sync_graph == {'graphs':8,'animation_sources':9,'bridge_sources':3,'foundation_only':1,'no_reverse_edges':1,'stripping':1}, 'incomplete actual synced-entry optional graph evidence')
    sync_clocks=sync_limits=sync_state=None
    if args.profile=='client':
        sync_clocks=proof('runtime.v2_m8_authored_sync_clocks','AUTHORED_SYNC_CLOCK')
        require(sync_clocks == {k:1 for k in ['markers','cyclic','fallback','normalized','same_clip','default_off','root_events','actual_pose','history','ownership','clone','hold_seek','replay2048']}, 'incomplete actual sync clocks/reference proof')
        sync_limits=proof('runtime.v2_m8_authored_sync_limits','AUTHORED_SYNC_LIMITS')
        require(sync_limits == {k:1 for k in ['markers256','bytes64','clips64','metadata','commands','nonloop','any_state','transactional']}, 'incomplete actual sync limits proof')
        sync_state=proof('runtime.v2_m8_authored_sync_state','AUTHORED_SYNC_STATE')
        require(sync_state == {k:1 for k in ['actual_state','actual_motor','root_once','triggers','layers','quota','palette','numeric','same_tick','effective_exit','hold','wall','no_replay','any_reentry','reset']}, 'incomplete actual synced state/motor transaction proof')
    layer_graph=proof('build.animation_profiles','ANIMATION_LAYER_PROFILES')
    require(layer_graph == {'graphs':8,'animation_sources':9,'bridge_sources':3,'foundation_only':1,'no_reverse_edges':1,'stripping':1}, 'incomplete authored layer graph/source proof')
    layer_model=layer_limits=None
    if args.profile == 'client':
        layer_model=proof('runtime.v2_m8_authored_character_layers','AUTHORED_LAYERS')
        require(all(layer_model.get(k)==1 for k in ['clocks','masks','composition','full_trs','history_interrupt','hold_seek_reset',
                'state_triggers','actual_motor','root_events_once','rollback','same_tick','clone_move','replay1024']), 'incomplete actual layered player/state/history/motor proof')
        layer_limits=proof('runtime.v2_m8_authored_layer_limits','AUTHORED_LAYERS_LIMITS')
        require(all(layer_limits.get(k)==1 for k in ['layers16','joints512','samples1048576','metadata','commands','precision','transactional']), 'incomplete owned layer capacity/refusal proof')
    paragraph_edit_graph=proof('build.runtime_text_layout_profiles','PARAGRAPH_EDIT_PROFILES')
    require(paragraph_edit_graph == {'graphs':10,'sources':3,'icu_private':1,'no_reverse_edges':1,'stripping':1}, 'incomplete actual paragraph editing optional graph proof')
    paragraph_edit=paragraph_edit_limits=None
    if args.profile == 'client':
        paragraph_edit=proof('runtime_text.paragraph_editing','PARAGRAPH_EDIT')
        require(all(paragraph_edit.get(k)==1 for k in ['native_packets','bidi_ligature','graphemes','selection','logical_movement',
                'ime_range','cancel','undo','stale_source','ownership','replay512']), 'incomplete actual native paragraph edit/IME proof')
        paragraph_edit_limits=proof('runtime_text.paragraph_editing_limits','PARAGRAPH_EDIT_LIMITS')
        require(all(paragraph_edit_limits.get(k)==1 for k in ['bytes4096','scalars1024','history64','utf8','controls','prospective_ime',
                'foreign','transactional']), 'incomplete actual edit bound/refusal proof')
    paragraph_view_graph=proof('build.runtime_text_layout_profiles','PARAGRAPH_EDIT_VIEW_PROFILES')
    require(paragraph_view_graph == {'graphs':10,'sources':3,'icu_private':1,'no_reverse_edges':1,'stripping':1}, 'incomplete actual edit presentation graph proof')
    paragraph_view=paragraph_view_limits=None
    if args.profile == 'client':
        paragraph_view=proof('runtime_text.paragraph_edit_view','PARAGRAPH_EDIT_VIEW')
        require(all(paragraph_view.get(k)==1 for k in ['native_fonts','indexed_pixels','painter_order','scissor','bidi_gaps','affinity',
                'ligature_edges','preedit_projection','source_unchanged','ownership']), 'incomplete actual edit presentation/pixel proof')
        paragraph_view_limits=proof('runtime_text.paragraph_edit_view_limits','PARAGRAPH_EDIT_VIEW_LIMITS')
        require(all(paragraph_view_limits.get(k)==1 for k in ['texture_ranges','styles','rectangles','native_failure','empty','clip','transactional']), 'incomplete actual presentation admission/refusal proof')
    paragraph_navigation_graph=proof('build.runtime_text_layout_profiles','PARAGRAPH_NAVIGATION_PROFILES')
    require(paragraph_navigation_graph == {'graphs':10,'sources':3,'icu_private':1,'no_reverse_edges':1,'stripping':1}, 'incomplete actual native navigation graph proof')
    paragraph_navigation=paragraph_navigation_limits=None
    if args.profile == 'client':
        paragraph_navigation=proof('runtime_text.paragraph_visual_navigation','PARAGRAPH_NAVIGATION')
        require(all(paragraph_navigation.get(k)==1 for k in ['native_fonts','bidi','click_render','wrap','ligature','vertical',
                'sticky_x','selection','geometry','ownership','replay1024']), 'incomplete actual visual native navigation proof')
        paragraph_navigation_limits=proof('runtime_text.paragraph_visual_navigation_limits','PARAGRAPH_NAVIGATION_LIMITS')
        require(all(paragraph_navigation_limits.get(k)==1 for k in ['commands','utf8','stale','ime','reset','stops8192','source1024','transactional']), 'incomplete actual navigation refusal/quota proof')
    audio_dsp_graph=proof('build.audio_playback_profiles','AUDIO_DSP_PROFILES')
    require(audio_dsp_graph == {'graphs':9,'sources':9,'no_reverse_edges':1,'stripping':1}, 'incomplete actual optional DSP source graph proof')
    audio_dsp_signal=audio_dsp_limits=audio_dsp_runtime=None
    if args.profile == 'client':
        audio_dsp_signal=proof('audio_playback.dsp_signal','AUDIO_DSP_SIGNAL')
        require(all(audio_dsp_signal.get(k)==1 for k in ['filters','transfer','compressor','limiter','delay','stereo',
                'partition','reset','no_allocation','replay1024']), 'incomplete actual DSP sample/no-allocation proof')
        audio_dsp_limits=proof('audio_playback.dsp_limits','AUDIO_DSP_LIMITS')
        require(all(audio_dsp_limits.get(k)==1 for k in ['metadata','nodes32','delay16777216','frames4096','finite','transactional','ownership']), 'incomplete actual DSP quota/refusal proof')
        audio_dsp_runtime=proof('audio_playback.dsp_runtime','AUDIO_DSP_RUNTIME')
        require(all(audio_dsp_runtime.get(k)==1 for k in ['actual_mixer','preclip','buses','residency','tail','failed_sink',
                'no_replay','reset_clear','reload','hook_failure']), 'incomplete actual mixer DSP integration proof')
    dsp_graph_profiles=proof('build.audio_playback_profiles','AUDIO_DSP_GRAPH_PROFILES')
    require(dsp_graph_profiles == {'graphs':9,'sources':9,'no_reverse_edges':1,'stripping':1}, 'incomplete actual optional DSP graph proof')
    dsp_graph_signal=dsp_graph_limits=dsp_graph_runtime=None
    if args.profile == 'client':
        dsp_graph_signal=proof('audio_playback.dsp_graph_signal','AUDIO_DSP_GRAPH_SIGNAL')
        require(all(dsp_graph_signal.get(k)==1 for k in ['dry_wet','diamond','signed','shared_once','permutation','partition',
                'reset','chain_parity','ownership','replay1024','no_allocation']), 'incomplete actual native DSP DAG signal proof')
        dsp_graph_limits=proof('audio_playback.dsp_graph_limits','AUDIO_DSP_GRAPH_LIMITS')
        require(all(dsp_graph_limits.get(k)==1 for k in ['metadata','topology','cycles','reachability','nodes32','edges128',
                'scratch2228224','delay16777216','frames4096','transactional']), 'incomplete actual DSP DAG admission proof')
        dsp_graph_runtime=proof('audio_playback.dsp_graph_runtime','AUDIO_DSP_GRAPH_RUNTIME')
        require(all(dsp_graph_runtime.get(k)==1 for k in ['actual_mixer','preclip','buses','residency','replacement','tail',
                'failed_sink','no_replay','reset_clear']), 'incomplete actual DSP DAG playback proof')
    automation_graph=proof('build.audio_playback_profiles','AUDIO_DSP_AUTOMATION_PROFILES')
    require(automation_graph == {'graphs':9,'sources':9,'no_reverse_edges':1,'stripping':1}, 'incomplete actual DSP automation graph proof')
    automation_signal=automation_limits=automation_runtime=None
    if args.profile == 'client':
        automation_signal=proof('audio_playback.dsp_automation_signal','AUDIO_DSP_AUTOMATION_SIGNAL')
        require(all(automation_signal.get(k)==1 for k in ['steps','ramps','interruption','partition','simultaneous','signed_edges',
                'thresholds','delay','cancel_reset','replay1024','no_allocation']), 'incomplete actual DSP automation sample proof')
        automation_limits=proof('audio_playback.dsp_automation_limits','AUDIO_DSP_AUTOMATION_LIMITS')
        require(all(automation_limits.get(k)==1 for k in ['metadata','events256','ramps1048576','frames4096','kind_range',
                'sorted_unique','finite','transactional']), 'incomplete actual DSP automation admission proof')
        automation_runtime=proof('audio_playback.dsp_automation_runtime','AUDIO_DSP_AUTOMATION_RUNTIME')
        require(all(automation_runtime.get(k)==1 for k in ['actual_mixer','prevalidation','voice_cursor','consumed_failure','no_replay',
                'residency','cancel_reset','mode','staged_lifetime']), 'incomplete actual DSP automation mixer proof')
    timeline_graph=proof('build.audio_playback_profiles','AUDIO_TIMELINE_PROFILES')
    require(timeline_graph == {'graphs':9,'sources':9,'no_reverse_edges':1,'stripping':1}, 'incomplete actual Timeline graph proof')
    timeline_sampling=timeline_limits=timeline_runtime=None
    if args.profile == 'client':
        timeline_sampling=proof('audio_playback.timeline_sampling','AUDIO_TIMELINE_SAMPLING')
        require(all(timeline_sampling.get(k)==1 for k in ['pure_curve', 'finite_extremes', 'fractional', 'partition', 'simultaneous', 'loop', 'partial', 'ownership', 'replay1024', 'no_allocation']), 'incomplete actual Timeline sampling proof')
        timeline_limits=proof('audio_playback.timeline_limits','AUDIO_TIMELINE_LIMITS')
        require(all(timeline_limits.get(k)==1 for k in ['tracks64', 'keys8192', 'track_keys1024', 'names128', 'duration86400', 'mapping', 'kind_range', 'events256', 'transactional']), 'incomplete actual Timeline limits proof')
        timeline_runtime=proof('audio_playback.timeline_runtime','AUDIO_TIMELINE_RUNTIME')
        require(all(timeline_runtime.get(k)==1 for k in ['actual_pcm', 'pause_seek', 'prevalidation', 'consumed_failure', 'no_replay', 'mode_rate', 'reset', 'reload_owner', 'processor_failure']), 'incomplete actual Timeline runtime proof')
    spatial_graph=proof('build.audio_playback_profiles','AUDIO_SPATIAL_PROFILES')
    require(spatial_graph == {'graphs':9,'sources':9,'no_reverse_edges':1,'stripping':1}, 'incomplete actual spatial graph proof')
    spatial_signal=spatial_limits=spatial_runtime=None
    if args.profile == 'client':
        spatial_signal=proof('audio_playback.spatial_signal','AUDIO_SPATIAL_SIGNAL')
        require(all(spatial_signal.get(k)==1 for k in ['basis', 'equal_power', 'distance', 'cones', 'doppler', 'coincidence', 'actual_pcm', 'replay1024', 'no_allocation']), 'incomplete actual spatial signal proof')
        spatial_limits=proof('audio_playback.spatial_limits','AUDIO_SPATIAL_LIMITS')
        require(all(spatial_limits.get(k)==1 for k in ['finite', 'world_bounds', 'orientation', 'profiles', 'voices256', 'transactional', 'no_allocation']), 'incomplete actual spatial limits proof')
        spatial_runtime=proof('audio_playback.spatial_runtime','AUDIO_SPATIAL_RUNTIME')
        require(all(spatial_runtime.get(k)==1 for k in ['stereo_fold', 'legacy', 'ownership', 'listener', 'buses_rooms', 'pre_dsp', 'pitch_cursor', 'pause', 'consumed_failure', 'no_replay', 'natural_cleanup', 'reload']), 'incomplete actual spatial runtime proof')
    convolution_graph=proof('build.audio_playback_profiles','AUDIO_CONVOLUTION_PROFILES')
    require(convolution_graph == {'graphs':9,'sources':9,'no_reverse_edges':1,'stripping':1}, 'incomplete actual convolution graph proof')
    convolution_signal=convolution_limits=convolution_runtime=None
    if args.profile == 'client':
        convolution_signal=proof('audio_playback.convolution_signal','AUDIO_CONVOLUTION_SIGNAL')
        require(all(convolution_signal.get(k)==1 for k in ['scalar_fir', 'boundaries', 'stereo', 'zero_latency', 'partition', 'reset', 'ownership', 'shared_once', 'wet_controls', 'replay1024', 'no_allocation']), 'incomplete actual convolution signal proof')
        convolution_limits=proof('audio_playback.convolution_limits','AUDIO_CONVOLUTION_LIMITS')
        require(all(convolution_limits.get(k)==1 for k in ['metadata', 'impulse65536', 'payload8390784', 'aggregate', 'absolute67108864', 'frames4096', 'transactional', 'typed_controls']), 'incomplete actual convolution limits proof')
        convolution_runtime=proof('audio_playback.convolution_runtime','AUDIO_CONVOLUTION_RUNTIME')
        require(all(convolution_runtime.get(k)==1 for k in ['actual_pcm', 'zero_latency', 'ownership', 'replacement', 'tail', 'consumed_failure', 'no_replay', 'reset', 'timeline_wet', 'cleanup']), 'incomplete actual convolution runtime proof')
    preparation_graph=proof('build.audio_playback_profiles','AUDIO_DSP_PREPARATION_PROFILES')
    require(preparation_graph == {'graphs':9,'sources':9,'core_jobs':1,'no_reverse_edges':1,'stripping':1}, 'incomplete actual DSP preparation graph proof')
    preparation_control=preparation_limits=preparation_runtime=None
    if args.profile == 'client':
        preparation_control=proof('audio_playback.preparation_control','AUDIO_DSP_PREPARATION_CONTROL')
        require(all(preparation_control.get(k)==1 for k in ['actual_core_worker', 'latest', 'gated', 'copied_ir', 'pending_old_audio', 'cancel', 'retryable_rate', 'owner_adoption', 'no_adoption_allocation']), 'incomplete actual DSP preparation control proof')
        preparation_limits=proof('audio_playback.preparation_limits','AUDIO_DSP_PREPARATION_LIMITS')
        require(all(preparation_limits.get(k)==1 for k in ['inspect_parity', 'inspect_no_allocation', 'slots8', 'copied_prepared_budgets', 'transactional', 'terminal_accounting', 'thread_guard']), 'incomplete actual DSP preparation limits proof')
        preparation_runtime=proof('audio_playback.preparation_runtime','AUDIO_DSP_PREPARATION_RUNTIME')
        require(all(preparation_runtime.get(k)==1 for k in ['replay1024', 'actual_pcm', 'history64', 'stopped_retry', 'restart', 'owner_thread', 'consumed_failure', 'no_replay', 'teardown', 'strong_adoption']), 'incomplete actual DSP preparation runtime proof')
    fade_graph=proof('build.audio_playback_profiles','AUDIO_DSP_FADE_PROFILES')
    require(fade_graph == {'graphs':9,'sources':9,'core_jobs':1,'no_reverse_edges':1,'stripping':1}, 'incomplete actual DSP fade graph proof')
    fade_signal=fade_limits=fade_runtime=None
    if args.profile == 'client':
        fade_signal=proof('audio_playback.fade_signal','AUDIO_DSP_FADE_SIGNAL')
        require(all(fade_signal.get(k)==1 for k in ['linear', 'partition', 'endpoint', 'history', 'old_new_ramps', 'payload', 'max1048576', 'replay1024', 'no_allocation']), 'incomplete actual DSP fade signal proof')
        fade_limits=proof('audio_playback.fade_limits','AUDIO_DSP_FADE_LIMITS')
        require(all(fade_limits.get(k)==1 for k in ['metadata', 'busy', 'rate_thread', 'transactional', 'controls', 'mixer_time', 'immediate', 'reset_clear', 'serial', 'retiring_bounds']), 'incomplete actual DSP fade limits proof')
        fade_runtime=proof('audio_playback.fade_runtime','AUDIO_DSP_FADE_RUNTIME')
        require(all(fade_runtime.get(k)==1 for k in ['actual_pcm', 'source_cleanup', 'old_ir_tail', 'consumed_failure', 'no_replay', 'closed_output', 'retiring_reclaimed', 'actual_core_worker', 'ready_busy_retry', 'queue_fade']), 'incomplete actual DSP fade runtime proof')
    impulse_graph=proof('build.audio_playback_profiles','AUDIO_IMPULSE_PROFILES')
    require(impulse_graph == {'graphs':9,'sources':9,'runtime_wave':1,'core_jobs':1,'no_reverse_edges':1,'stripping':1}, 'incomplete actual impulse source graph proof')
    impulse_decode=impulse_limits=impulse_jobs=None
    if args.profile == 'client':
        impulse_decode=proof('audio_playback.impulse_decode','AUDIO_IMPULSE_DECODE')
        require(all(impulse_decode.get(k)==1 for k in ['shared_wave', 'pcm16', 'float32', 'stereo', 'owning', 'actual_fft', 'legacy', 'no_allocation', 'replay1024']), 'incomplete actual impulse decode proof')
        impulse_limits=proof('audio_playback.impulse_limits','AUDIO_IMPULSE_LIMITS')
        require(all(impulse_limits.get(k)==1 for k in ['malformed', 'bounds', 'exact_rate', 'quota', 'paths', 'memory', 'package', 'host', 'cancellation']), 'incomplete actual impulse limits proof')
        impulse_jobs=proof('audio_playback.impulse_jobs','AUDIO_IMPULSE_JOBS')
        require(all(impulse_jobs.get(k)==1 for k in ['core_worker', 'no_owner_io', 'copied_uri', 'latest', 'cancellation', 'quotas', 'errors', 'actual_mixer', 'fade', 'owning_tail', 'failed_sink', 'no_replay']), 'incomplete actual impulse jobs proof')
    auxiliary_graph=proof('build.audio_playback_profiles','AUDIO_AUXILIARY_PROFILES')
    require(auxiliary_graph == {'graphs':9,'sources':9,'core_jobs':1,'no_reverse_edges':1,'stripping':1}, 'incomplete actual auxiliary source graph proof')
    auxiliary_signal=auxiliary_limits=auxiliary_runtime=None
    if args.profile == 'client':
        auxiliary_signal=proof('audio_playback.auxiliary_signal','AUDIO_AUXILIARY_SIGNAL')
        require(all(auxiliary_signal.get(k)==1 for k in ['per_voice', 'four_routes', 'room_gain', 'spatial', 'return_master_order', 'normalized', 'owning', 'replay1024', 'no_allocation']), 'incomplete actual auxiliary signal proof')
        auxiliary_limits=proof('audio_playback.auxiliary_limits','AUDIO_AUXILIARY_LIMITS')
        require(all(auxiliary_limits.get(k)==1 for k in ['metadata', 'slots4', 'rate_thread', 'strong_transfer', 'aggregate_delay', 'aggregate_ir', 'scratch', 'retry', 'no_consume']), 'incomplete actual auxiliary limits proof')
        auxiliary_runtime=proof('audio_playback.auxiliary_runtime','AUDIO_AUXILIARY_RUNTIME')
        require(all(auxiliary_runtime.get(k)==1 for k in ['core_worker', 'vfs_to_return', 'ready_retry', 'actual_pcm', 'tail', 'muted_advance', 'pause', 'reset_clear', 'failure_no_replay', 'reload', 'callback_failure']), 'incomplete actual auxiliary runtime proof')
    timeline_model=None
    if args.profile == 'client':
        timeline_model=proof('renderer.native_timeline_model','RHI_NATIVE_TIMELINE_MODEL')
        require(timeline_model == {'default_off': 1, 'validation_refuses': 1, 'no_emulation': 1, 'ownership_model': 1}, 'incomplete native timeline default/refusal/ownership model')
    gpu_additive_packet=None
    if args.profile == 'client':
        gpu_additive_packet=proof('gpu_skinning.additive_packet','GPU_ADDITIVE_PACKET')
        require(gpu_additive_packet == {'reference':1,'mask256':1,'ownership':1,'canonical':1,'bounds':1,'validation_refuses':1}, 'incomplete GPU additive packet proof')
    require(source() == args.source_sha, 'source changed during native tests')
    ordered_model=ordered_native=ordered_gpu_driven=None
    if args.profile == 'client':
        ordered_model=proof('renderer.gpu_ordered_graph_model','GRAPH_GPU_ORDERED_MODEL')
        require(ordered_model == {'cap64': 1, 'admission': 1, 'no_prefix_wait': 1, 'dependencies': 1, 'serial_parallel': 1, 'lifetime': 1, 'retry': 1, 'cancellation': 1, 'errors': 1, 'default_preserved': 1}, 'incomplete GPU ordered graph model')
    pool_model=pool_native=None
    if args.profile == 'client':
        pool_model=proof('renderer.texture_pool_model','GRAPH_TEXTURE_POOL_MODEL')
        require(pool_model == {'cap64': 1, 'bytes': 1, 'exact_key': 1, 'pending_lease': 1, 'collect': 1, 'thread': 1, 'facade': 1, 'trim_retry': 1, 'errors': 1, 'quarantine': 1, 'admission': 1}, 'incomplete completed texture lease model')
    lifetime_model=lifetime_native=None
    if args.profile == 'client':
        lifetime_model=proof('renderer.transient_lifetime_model','GRAPH_TRANSIENT_LIFETIME_MODEL')
        require(lifetime_model == {'intervals': 1, 'overlap': 1, 'exact_key': 1, 'reversed_ids': 1, 'physical_conflicts': 1, 'independent_workers': 1, 'unique_owner': 1, 'collect_retry': 1, 'errors_cancel': 1, 'cpu_wait': 1, 'quarantine': 1, 'immutable_default': 1, 'unused': 1}, 'incomplete logical transient interval/physical owner model')
    queue_model=queue_native=queue_graph=None
    if args.profile == 'client':
        queue_model=proof('renderer.native_queue_model','RHI_NATIVE_QUEUE_MODEL')
        require(queue_model == {'default_off': 1, 'requires_timeline': 1, 'validation_refuses': 1, 'no_emulation': 1, 'ownership_model': 1}, 'incomplete native queue default/refusal model')
    summary = {'schema_version': 1, 'profile': args.profile, 'source_sha': args.source_sha,
               'recipe_sha256': hashlib.sha256(recipe_path.read_bytes()).hexdigest(),
               'link_mode': args.link_mode, 'configuration': cache.get('CMAKE_BUILD_TYPE'),
               'tests': required, 'status': 'passed_selected_current_source_profile',
               'continuous_24h': False, 'full_v2_accepted': False,
                'gpu_additive_packet':gpu_additive_packet,
               'native_queue_handoffs': {'model':queue_model,'native':queue_native,'graph':queue_graph,
                   'native_gpu_executed':False,'metal_device_accepted':False,'full_gfx_accepted':False,'separate_families_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h', 'Engine/RHI/src/DeviceFactory.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/src/OwnedCommandQueue.h', 'Engine/RHI/CMakeLists.txt', 'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h', 'Engine/Renderer/src/RenderGraph.cpp', 'Tests/Renderer/OwnedSubmissionTests.cpp', 'Tests/Renderer/DeferredRenderGraphTests.cpp', 'Tests/Renderer/CMakeLists.txt', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
               'transient_lifetimes': {'model':lifetime_model,'native':lifetime_native,
                   'native_gpu_executed':False,'metal_device_accepted':False,'full_gfx_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h', 'Engine/RHI/src/DeviceFactory.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/src/OwnedCommandQueue.h', 'Engine/RHI/CMakeLists.txt', 'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h', 'Engine/Renderer/src/RenderGraph.cpp', 'Tests/Renderer/OwnedSubmissionTests.cpp', 'Tests/Renderer/DeferredRenderGraphTests.cpp', 'Tests/Renderer/CMakeLists.txt', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
               'texture_pool': {'model':pool_model,'native':pool_native,
                   'native_gpu_executed':False,'metal_device_accepted':False,'full_gfx_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h', 'Engine/RHI/src/DeviceFactory.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/src/OwnedCommandQueue.h', 'Engine/RHI/CMakeLists.txt', 'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h', 'Engine/Renderer/src/RenderGraph.cpp', 'Tests/Renderer/OwnedSubmissionTests.cpp', 'Tests/Renderer/DeferredRenderGraphTests.cpp', 'Tests/Renderer/CMakeLists.txt', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
               'gpu_ordered_graph': {'model':ordered_model,'native':ordered_native,'gpu_driven':ordered_gpu_driven,
                   'native_gpu_executed':False,'metal_device_accepted':False,'full_gfx_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h', 'Engine/RHI/src/DeviceFactory.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/src/OwnedCommandQueue.h', 'Engine/RHI/CMakeLists.txt', 'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h', 'Engine/Renderer/src/RenderGraph.cpp', 'Tests/Renderer/OwnedSubmissionTests.cpp', 'Tests/Renderer/DeferredRenderGraphTests.cpp', 'Tests/Renderer/CMakeLists.txt', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
                'native_submission_timeline': {'model':timeline_model,'native':None,'graph':None,'gpu_driven':None,
                   'native_gpu_executed':False,'metal_device_accepted':False,'full_gfx_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h', 'Engine/RHI/src/DeviceFactory.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/src/OwnedCommandQueue.h', 'Engine/RHI/CMakeLists.txt', 'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h', 'Engine/Renderer/src/RenderGraph.cpp', 'Tests/Renderer/OwnedSubmissionTests.cpp', 'Tests/Renderer/DeferredRenderGraphTests.cpp', 'Tests/Renderer/CMakeLists.txt', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
                'audio_auxiliary': {'graph':auxiliary_graph,'signal':auxiliary_signal,'limits':auxiliary_limits,'runtime':auxiliary_runtime,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/AudioPlayback/src/Auxiliary.h', 'Engine/AudioPlayback/src/Auxiliary.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/AudioPlayback.h', 'Engine/AudioPlayback/src/AudioPlayback.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Preparation.h', 'Engine/AudioPlayback/src/Preparation.cpp', 'Engine/Runtime/include/Nexora/Runtime/GameplayAudio.h', 'Engine/Runtime/src/GameplayAudio.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Dsp.h', 'Engine/AudioPlayback/src/Dsp.cpp', 'Engine/AudioPlayback/CMakeLists.txt', 'Config/Modules/modules.json', 'Tests/AudioPlayback/AuxiliaryTests.cpp', 'Tests/AudioPlayback/DspTests.cpp', 'Tests/AudioPlayback/CMakeLists.txt', 'Tools/Build/VerifyAudioPlaybackProfiles.py']}},
                'audio_impulse': {'graph':impulse_graph,'decode':impulse_decode,'limits':impulse_limits,'jobs':impulse_jobs,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/AudioPlayback/include/Nexora/AudioPlayback/Impulse.h', 'Engine/AudioPlayback/src/Impulse.cpp', 'Engine/Runtime/include/Nexora/Runtime/Wave.h', 'Engine/Runtime/src/Wave.cpp', 'Engine/Runtime/src/GameplayAudio.cpp', 'Engine/Runtime/CMakeLists.txt', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Preparation.h', 'Engine/AudioPlayback/src/Preparation.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Dsp.h', 'Engine/AudioPlayback/src/Dsp.cpp', 'Engine/AudioPlayback/src/Convolution.h', 'Engine/AudioPlayback/src/Convolution.cpp', 'Engine/AudioPlayback/CMakeLists.txt', 'Engine/Core/include/Nexora/Core/Vfs.h', 'Engine/Core/src/Vfs.cpp', 'Tests/AudioPlayback/ImpulseTests.cpp', 'Tests/AudioPlayback/DspTests.cpp', 'Tests/AudioPlayback/CMakeLists.txt', 'Tools/Build/VerifyAudioPlaybackProfiles.py']}},
                'audio_fade': {'graph':fade_graph,'signal':fade_signal,'limits':fade_limits,'runtime':fade_runtime,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/AudioPlayback/include/Nexora/AudioPlayback/AudioPlayback.h', 'Engine/AudioPlayback/src/AudioPlayback.cpp', 'Engine/AudioPlayback/src/Fade.h', 'Engine/AudioPlayback/src/Fade.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Preparation.h', 'Engine/AudioPlayback/src/Preparation.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Dsp.h', 'Engine/AudioPlayback/src/Dsp.cpp', 'Engine/AudioPlayback/CMakeLists.txt', 'Tests/AudioPlayback/FadeTests.cpp', 'Tests/AudioPlayback/DspTests.cpp', 'Tests/AudioPlayback/CMakeLists.txt', 'Tools/Build/VerifyAudioPlaybackProfiles.py']}},
                'audio_preparation': {'graph':preparation_graph,'control':preparation_control,'limits':preparation_limits,'runtime':preparation_runtime,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/AudioPlayback/include/Nexora/AudioPlayback/Preparation.h', 'Engine/AudioPlayback/src/Preparation.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Dsp.h', 'Engine/AudioPlayback/src/Dsp.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/AudioPlayback.h', 'Engine/AudioPlayback/src/AudioPlayback.cpp', 'Engine/AudioPlayback/CMakeLists.txt', 'Config/Modules/modules.json', 'Tests/AudioPlayback/PreparationTests.cpp', 'Tests/AudioPlayback/DspTests.cpp', 'Tests/AudioPlayback/CMakeLists.txt', 'Tools/Build/VerifyAudioPlaybackProfiles.py', 'Engine/Core/include/Nexora/Core/JobSystem.h', 'Engine/Core/src/JobSystem.cpp', 'Engine/Core/include/Nexora/Core/Cancellation.h']}},
                'audio_convolution': {'graph':convolution_graph,'signal':convolution_signal,'limits':convolution_limits,'runtime':convolution_runtime,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/AudioPlayback/include/Nexora/AudioPlayback/Dsp.h', 'Engine/AudioPlayback/src/Dsp.cpp', 'Engine/AudioPlayback/src/Convolution.h', 'Engine/AudioPlayback/src/Convolution.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/AudioPlayback.h', 'Engine/AudioPlayback/src/AudioPlayback.cpp', 'Engine/AudioPlayback/src/Timeline.cpp', 'Engine/AudioPlayback/CMakeLists.txt', 'Tests/AudioPlayback/ConvolutionTests.cpp', 'Tests/AudioPlayback/DspTests.cpp', 'Tests/AudioPlayback/CMakeLists.txt', 'Tools/Build/VerifyAudioPlaybackProfiles.py']}},
                'audio_spatial': {'graph':spatial_graph,'signal':spatial_signal,'limits':spatial_limits,'runtime':spatial_runtime,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/AudioPlayback/include/Nexora/AudioPlayback/Spatial.h', 'Engine/AudioPlayback/src/Spatial.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/AudioPlayback.h', 'Engine/AudioPlayback/src/AudioPlayback.cpp', 'Engine/Runtime/include/Nexora/Runtime/GameplayAudio.h', 'Engine/Runtime/src/GameplayAudio.cpp', 'Engine/Foundation/include/Nexora/Math/Math.h', 'Engine/AudioPlayback/CMakeLists.txt', 'Tests/AudioPlayback/SpatialTests.cpp', 'Tests/AudioPlayback/DspTests.cpp', 'Tests/AudioPlayback/CMakeLists.txt', 'Tools/Build/VerifyAudioPlaybackProfiles.py']}},
                'audio_timeline': {'graph':timeline_graph,'sampling':timeline_sampling,'limits':timeline_limits,'runtime':timeline_runtime,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/AudioPlayback/include/Nexora/AudioPlayback/Timeline.h', 'Engine/AudioPlayback/src/Timeline.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/AudioPlayback.h', 'Engine/AudioPlayback/src/AudioPlayback.cpp', 'Engine/Runtime/include/Nexora/Runtime/GameplayAudio.h', 'Engine/Runtime/src/GameplayAudio.cpp', 'Engine/Runtime/include/Nexora/Runtime/PresentationV2.h', 'Engine/Runtime/src/PresentationV2.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Dsp.h', 'Engine/AudioPlayback/CMakeLists.txt', 'Tests/AudioPlayback/TimelineTests.cpp', 'Tests/AudioPlayback/DspTests.cpp', 'Tests/AudioPlayback/CMakeLists.txt', 'Tools/Build/VerifyAudioPlaybackProfiles.py']}},
                'audio_dsp_automation': {'graph':automation_graph,'signal':automation_signal,'limits':automation_limits,'runtime':automation_runtime,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in [
                       'Engine/AudioPlayback/include/Nexora/AudioPlayback/Dsp.h','Engine/AudioPlayback/src/Dsp.cpp',
                       'Engine/AudioPlayback/include/Nexora/AudioPlayback/AudioPlayback.h','Engine/AudioPlayback/src/AudioPlayback.cpp',
                       'Engine/Runtime/include/Nexora/Runtime/GameplayAudio.h','Engine/Runtime/src/GameplayAudio.cpp',
                       'Engine/AudioPlayback/CMakeLists.txt','Tests/AudioPlayback/DspTests.cpp','Tests/AudioPlayback/DspGraphTests.cpp','Tests/AudioPlayback/DspAutomationTests.cpp',
                       'Tests/AudioPlayback/CMakeLists.txt','Tools/Build/VerifyAudioPlaybackProfiles.py']}},
                'audio_dsp_graph': {'graph':dsp_graph_profiles,'signal':dsp_graph_signal,'limits':dsp_graph_limits,'runtime':dsp_graph_runtime,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in [
                       'Engine/AudioPlayback/include/Nexora/AudioPlayback/Dsp.h','Engine/AudioPlayback/src/Dsp.cpp',
                       'Engine/AudioPlayback/include/Nexora/AudioPlayback/AudioPlayback.h','Engine/AudioPlayback/src/AudioPlayback.cpp',
                       'Engine/Runtime/include/Nexora/Runtime/GameplayAudio.h','Engine/Runtime/src/GameplayAudio.cpp',
                       'Engine/AudioPlayback/CMakeLists.txt','Tests/AudioPlayback/DspTests.cpp','Tests/AudioPlayback/DspGraphTests.cpp',
                       'Tests/AudioPlayback/CMakeLists.txt','Tools/Build/VerifyAudioPlaybackProfiles.py']}},
                'audio_dsp': {'graph':audio_dsp_graph,'signal':audio_dsp_signal,'limits':audio_dsp_limits,'runtime':audio_dsp_runtime,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in [
                       'Engine/AudioPlayback/include/Nexora/AudioPlayback/Dsp.h','Engine/AudioPlayback/src/Dsp.cpp',
                       'Engine/AudioPlayback/include/Nexora/AudioPlayback/AudioPlayback.h','Engine/AudioPlayback/src/AudioPlayback.cpp',
                       'Engine/Runtime/include/Nexora/Runtime/GameplayAudio.h','Engine/Runtime/src/GameplayAudio.cpp',
                       'Engine/AudioPlayback/CMakeLists.txt','Tests/AudioPlayback/DspTests.cpp',
                       'Tests/AudioPlayback/CMakeLists.txt','Tools/Build/VerifyAudioPlaybackProfiles.py']}},
                'paragraph_navigation': {'graph':paragraph_navigation_graph,'model':paragraph_navigation,'limits':paragraph_navigation_limits,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in [
                       'Engine/RuntimeTextLayout/include/Nexora/RuntimeTextLayout/Presentation.h','Engine/RuntimeTextLayout/src/Presentation.cpp',
                       'Engine/RuntimeTextLayout/include/Nexora/RuntimeTextLayout/Paragraph.h','Engine/RuntimeTextLayout/src/Paragraph.cpp',
                       'Engine/RuntimeTextLayout/include/Nexora/RuntimeTextLayout/Editor.h','Engine/RuntimeTextLayout/src/Editor.cpp',
                       'Engine/RuntimeTextLayout/CMakeLists.txt','Tests/RuntimeTextLayout/NavigationTests.cpp',
                       'Tests/RuntimeTextLayout/CMakeLists.txt','Tools/Build/VerifyRuntimeTextLayoutProfiles.py']}},
                'paragraph_edit_view': {'graph':paragraph_view_graph,'model':paragraph_view,'limits':paragraph_view_limits,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in [
                       'Engine/RuntimeTextLayout/include/Nexora/RuntimeTextLayout/Presentation.h','Engine/RuntimeTextLayout/src/Presentation.cpp',
                       'Engine/RuntimeTextLayout/include/Nexora/RuntimeTextLayout/Paragraph.h','Engine/RuntimeTextLayout/src/Paragraph.cpp',
                       'Engine/RuntimeTextLayout/include/Nexora/RuntimeTextLayout/Editor.h','Engine/RuntimeTextLayout/src/Editor.cpp',
                       'Engine/RuntimeTextLayout/CMakeLists.txt','Tests/RuntimeTextLayout/EditPresentationTests.cpp',
                       'Tests/RuntimeTextLayout/CMakeLists.txt','Tools/Build/VerifyRuntimeTextLayoutProfiles.py']}},
                'paragraph_editing': {'graph':paragraph_edit_graph,'model':paragraph_edit,'limits':paragraph_edit_limits,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in [
                       'Engine/Runtime/include/Nexora/Runtime/InputUi.h','Engine/Runtime/src/InputUi.cpp',
                       'Engine/RuntimeTextLayout/include/Nexora/RuntimeTextLayout/Paragraph.h','Engine/RuntimeTextLayout/src/Paragraph.cpp',
                       'Engine/RuntimeTextLayout/include/Nexora/RuntimeTextLayout/Editor.h','Engine/RuntimeTextLayout/src/Editor.cpp',
                       'Engine/RuntimeTextLayout/CMakeLists.txt','Tests/RuntimeTextLayout/EditingTests.cpp',
                       'Tests/RuntimeTextLayout/CMakeLists.txt','Tools/Build/VerifyRuntimeTextLayoutProfiles.py']}},
                'replicated_interpolation': {**interpolation_proofs,'sdk':message_sdk,'native_cpu_executed':args.profile=='client','native_network_executed':args.profile=='client','physical_accepted':False,'production_accepted':False,'full_replication_owner_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Network/include/Nexora/Network/Replication.h', 'Engine/Network/src/Replication.cpp', 'Engine/Network/include/Nexora/Network/MessageChannel.h', 'Engine/Network/src/MessageChannel.cpp', 'Engine/Network/CMakeLists.txt', 'Engine/Network/include/Nexora/Network/Transport.h', 'Engine/Network/src/Transport.cpp', 'Engine/Network/include/Nexora/Network/DatagramTransport.h', 'Engine/Network/src/DatagramTransport.cpp', 'Engine/Network/include/Nexora/Network/SocketProvider.h', 'Engine/Network/src/SocketProvider.cpp', 'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp', 'Engine/Network/src/NetworkInternal.h', 'Tests/Network/MessageChannelTestData.h', 'Tests/Network/DeltaPacketTestData.h', 'Tests/Network/DeltaPacketTests.cpp', 'Tests/Network/DeltaPacketNativeTests.cpp', 'Tests/Network/DeltaPacketProcessTests.py', 'Tests/Network/DeltaPacketWireProcessTests.py', 'Tests/Network/NativeProcessTests.py', 'Tests/Network/CMakeLists.txt', 'Tests/Network/VerifyHeadlessDependency.py', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', '.github/workflows/cloud-integration.yml', 'Engine/Network/include/Nexora/Network/SnapshotStream.h', 'Engine/Network/src/SnapshotStream.cpp', 'Tests/Network/SnapshotStreamTestData.h', 'Tests/Network/SnapshotStreamTests.cpp', 'Tests/Network/SnapshotStreamNativeHost.h', 'Tests/Network/SnapshotStreamNativeTests.cpp', 'Tests/Network/SnapshotStreamProcessTests.py', 'Tests/Network/SnapshotStreamWireProcessTests.py', 'Tools/Build/VerifyNetworkIntegrationProfiles.py', 'Tests/Network/DatagramPacingTestData.h', 'Tests/Network/DatagramPacingTests.cpp', 'Tests/Network/DatagramPacingWitness.h', 'Tests/Network/DatagramPacingNativeTests.cpp', 'Tests/Network/DatagramPacingProcessTests.py', 'Tests/Network/DatagramPacingWireProcessTests.py', 'Engine/Network/include/Nexora/Network/DatagramCongestion.h', 'Tests/Network/DatagramCongestionTestData.h', 'Tests/Network/DatagramCongestionTests.cpp', 'Tests/Network/DatagramCongestionNativeTests.cpp', 'Tests/Network/DatagramCongestionProcessTests.py', 'Tests/Network/DatagramCongestionWireProcessTests.py', 'Engine/Network/include/Nexora/Network/InterestSnapshot.h', 'Tests/Network/InterestSnapshotTests.cpp', 'Tests/Network/InterestSnapshotCompositionTests.cpp', 'Tests/Network/InterestSnapshotProcessTests.py', 'Engine/Network/include/Nexora/Network/EntityMapping.h', 'Engine/Network/src/EntityMapping.cpp', 'Engine/Network/include/Nexora/Network/Dormancy.h', 'Engine/Network/src/Dormancy.cpp', 'Engine/Network/include/Nexora/Network/EntityView.h', 'Tests/Network/EntityViewTestData.h', 'Tests/Network/EntityViewTests.cpp', 'Tests/Network/EntityViewNativeTests.cpp', 'Tests/Network/EntityViewProcessTests.py', 'Tests/Network/EntityViewWireProcessTests.py', 'Engine/NetworkIntegration/include/Nexora/NetworkIntegration/Api.h', 'Engine/NetworkIntegration/include/Nexora/NetworkIntegration/CharacterPrediction.h', 'Engine/NetworkIntegration/src/CharacterPrediction.cpp', 'Engine/NetworkIntegration/CMakeLists.txt', 'Engine/Runtime/include/Nexora/Runtime/Runtime.h', 'Engine/Runtime/src/Runtime.cpp', 'Tests/Runtime/CMakeLists.txt', 'Engine/NetworkIntegration/include/Nexora/NetworkIntegration/ReplicatedWorld.h', 'Engine/NetworkIntegration/src/ReplicatedWorld.cpp', 'Tests/Runtime/ReplicatedWorldTestData.h', 'Tests/Runtime/ReplicatedWorldTests.cpp', 'Tests/Runtime/ReplicatedWorldNativeTests.cpp', 'Tests/Runtime/ReplicatedWorldProcessTests.py', 'Tests/Runtime/ReplicatedWorldWireProcessTests.py', 'Engine/NetworkIntegration/include/Nexora/NetworkIntegration/ReplicatedInterpolation.h', 'Tests/Runtime/ReplicatedInterpolationTestData.h', 'Tests/Runtime/ReplicatedInterpolationTests.cpp', 'Tests/Runtime/ReplicatedInterpolationNativeTests.cpp', 'Tests/Runtime/ReplicatedInterpolationProcessTests.py', 'Tests/Runtime/ReplicatedInterpolationWireProcessTests.py']}},
                'replicated_world': {**replicated_world_proofs,'sdk':message_sdk,'native_cpu_executed':args.profile=='client','native_network_executed':args.profile=='client','physical_accepted':False,'production_accepted':False,'full_replication_owner_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Network/include/Nexora/Network/Replication.h', 'Engine/Network/src/Replication.cpp', 'Engine/Network/include/Nexora/Network/MessageChannel.h', 'Engine/Network/src/MessageChannel.cpp', 'Engine/Network/CMakeLists.txt', 'Engine/Network/include/Nexora/Network/Transport.h', 'Engine/Network/src/Transport.cpp', 'Engine/Network/include/Nexora/Network/DatagramTransport.h', 'Engine/Network/src/DatagramTransport.cpp', 'Engine/Network/include/Nexora/Network/SocketProvider.h', 'Engine/Network/src/SocketProvider.cpp', 'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp', 'Engine/Network/src/NetworkInternal.h', 'Tests/Network/MessageChannelTestData.h', 'Tests/Network/DeltaPacketTestData.h', 'Tests/Network/DeltaPacketTests.cpp', 'Tests/Network/DeltaPacketNativeTests.cpp', 'Tests/Network/DeltaPacketProcessTests.py', 'Tests/Network/DeltaPacketWireProcessTests.py', 'Tests/Network/NativeProcessTests.py', 'Tests/Network/CMakeLists.txt', 'Tests/Network/VerifyHeadlessDependency.py', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', '.github/workflows/cloud-integration.yml', 'Engine/Network/include/Nexora/Network/SnapshotStream.h', 'Engine/Network/src/SnapshotStream.cpp', 'Tests/Network/SnapshotStreamTestData.h', 'Tests/Network/SnapshotStreamTests.cpp', 'Tests/Network/SnapshotStreamNativeHost.h', 'Tests/Network/SnapshotStreamNativeTests.cpp', 'Tests/Network/SnapshotStreamProcessTests.py', 'Tests/Network/SnapshotStreamWireProcessTests.py', 'Tools/Build/VerifyNetworkIntegrationProfiles.py', 'Tests/Network/DatagramPacingTestData.h', 'Tests/Network/DatagramPacingTests.cpp', 'Tests/Network/DatagramPacingWitness.h', 'Tests/Network/DatagramPacingNativeTests.cpp', 'Tests/Network/DatagramPacingProcessTests.py', 'Tests/Network/DatagramPacingWireProcessTests.py', 'Engine/Network/include/Nexora/Network/DatagramCongestion.h', 'Tests/Network/DatagramCongestionTestData.h', 'Tests/Network/DatagramCongestionTests.cpp', 'Tests/Network/DatagramCongestionNativeTests.cpp', 'Tests/Network/DatagramCongestionProcessTests.py', 'Tests/Network/DatagramCongestionWireProcessTests.py', 'Engine/Network/include/Nexora/Network/InterestSnapshot.h', 'Tests/Network/InterestSnapshotTests.cpp', 'Tests/Network/InterestSnapshotCompositionTests.cpp', 'Tests/Network/InterestSnapshotProcessTests.py', 'Engine/Network/include/Nexora/Network/EntityMapping.h', 'Engine/Network/src/EntityMapping.cpp', 'Engine/Network/include/Nexora/Network/Dormancy.h', 'Engine/Network/src/Dormancy.cpp', 'Engine/Network/include/Nexora/Network/EntityView.h', 'Tests/Network/EntityViewTestData.h', 'Tests/Network/EntityViewTests.cpp', 'Tests/Network/EntityViewNativeTests.cpp', 'Tests/Network/EntityViewProcessTests.py', 'Tests/Network/EntityViewWireProcessTests.py', 'Engine/NetworkIntegration/include/Nexora/NetworkIntegration/Api.h', 'Engine/NetworkIntegration/include/Nexora/NetworkIntegration/CharacterPrediction.h', 'Engine/NetworkIntegration/src/CharacterPrediction.cpp', 'Engine/NetworkIntegration/CMakeLists.txt', 'Engine/Runtime/include/Nexora/Runtime/Runtime.h', 'Engine/Runtime/src/Runtime.cpp', 'Tests/Runtime/CMakeLists.txt', 'Engine/NetworkIntegration/include/Nexora/NetworkIntegration/ReplicatedWorld.h', 'Engine/NetworkIntegration/src/ReplicatedWorld.cpp', 'Tests/Runtime/ReplicatedWorldTestData.h', 'Tests/Runtime/ReplicatedWorldTests.cpp', 'Tests/Runtime/ReplicatedWorldNativeTests.cpp', 'Tests/Runtime/ReplicatedWorldProcessTests.py', 'Tests/Runtime/ReplicatedWorldWireProcessTests.py']}},
                'entity_view': {**entity_view_proofs,'sdk':message_sdk,'native_network_executed':True,'complete_scoped_view':True,'physical_accepted':False,'production_accepted':False,'full_replication_owner_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Network/include/Nexora/Network/Replication.h', 'Engine/Network/src/Replication.cpp', 'Engine/Network/include/Nexora/Network/MessageChannel.h', 'Engine/Network/src/MessageChannel.cpp', 'Engine/Network/CMakeLists.txt', 'Engine/Network/include/Nexora/Network/Transport.h', 'Engine/Network/src/Transport.cpp', 'Engine/Network/include/Nexora/Network/DatagramTransport.h', 'Engine/Network/src/DatagramTransport.cpp', 'Engine/Network/include/Nexora/Network/SocketProvider.h', 'Engine/Network/src/SocketProvider.cpp', 'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp', 'Engine/Network/src/NetworkInternal.h', 'Tests/Network/MessageChannelTestData.h', 'Tests/Network/DeltaPacketTestData.h', 'Tests/Network/DeltaPacketTests.cpp', 'Tests/Network/DeltaPacketNativeTests.cpp', 'Tests/Network/DeltaPacketProcessTests.py', 'Tests/Network/DeltaPacketWireProcessTests.py', 'Tests/Network/NativeProcessTests.py', 'Tests/Network/CMakeLists.txt', 'Tests/Network/VerifyHeadlessDependency.py', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', '.github/workflows/cloud-integration.yml', 'Engine/Network/include/Nexora/Network/SnapshotStream.h', 'Engine/Network/src/SnapshotStream.cpp', 'Tests/Network/SnapshotStreamTestData.h', 'Tests/Network/SnapshotStreamTests.cpp', 'Tests/Network/SnapshotStreamNativeHost.h', 'Tests/Network/SnapshotStreamNativeTests.cpp', 'Tests/Network/SnapshotStreamProcessTests.py', 'Tests/Network/SnapshotStreamWireProcessTests.py', 'Tools/Build/VerifyNetworkIntegrationProfiles.py', 'Tests/Network/DatagramPacingTestData.h', 'Tests/Network/DatagramPacingTests.cpp', 'Tests/Network/DatagramPacingWitness.h', 'Tests/Network/DatagramPacingNativeTests.cpp', 'Tests/Network/DatagramPacingProcessTests.py', 'Tests/Network/DatagramPacingWireProcessTests.py', 'Engine/Network/include/Nexora/Network/DatagramCongestion.h', 'Tests/Network/DatagramCongestionTestData.h', 'Tests/Network/DatagramCongestionTests.cpp', 'Tests/Network/DatagramCongestionNativeTests.cpp', 'Tests/Network/DatagramCongestionProcessTests.py', 'Tests/Network/DatagramCongestionWireProcessTests.py', 'Engine/Network/include/Nexora/Network/InterestSnapshot.h', 'Tests/Network/InterestSnapshotTests.cpp', 'Tests/Network/InterestSnapshotCompositionTests.cpp', 'Tests/Network/InterestSnapshotProcessTests.py', 'Engine/Network/include/Nexora/Network/EntityMapping.h', 'Engine/Network/src/EntityMapping.cpp', 'Engine/Network/include/Nexora/Network/Dormancy.h', 'Engine/Network/src/Dormancy.cpp', 'Engine/Network/include/Nexora/Network/EntityView.h', 'Tests/Network/EntityViewTestData.h', 'Tests/Network/EntityViewTests.cpp', 'Tests/Network/EntityViewNativeTests.cpp', 'Tests/Network/EntityViewProcessTests.py', 'Tests/Network/EntityViewWireProcessTests.py']}},
                'interest_snapshot': {**interest_proofs,'sdk':message_sdk,'native_cpu_executed':True,'immutable_snapshot':True,'physical_accepted':False,'production_accepted':False,'full_replication_owner_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Network/include/Nexora/Network/Replication.h', 'Engine/Network/src/Replication.cpp', 'Engine/Network/include/Nexora/Network/MessageChannel.h', 'Engine/Network/src/MessageChannel.cpp', 'Engine/Network/CMakeLists.txt', 'Engine/Network/include/Nexora/Network/Transport.h', 'Engine/Network/src/Transport.cpp', 'Engine/Network/include/Nexora/Network/DatagramTransport.h', 'Engine/Network/src/DatagramTransport.cpp', 'Engine/Network/include/Nexora/Network/SocketProvider.h', 'Engine/Network/src/SocketProvider.cpp', 'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp', 'Engine/Network/src/NetworkInternal.h', 'Tests/Network/MessageChannelTestData.h', 'Tests/Network/DeltaPacketTestData.h', 'Tests/Network/DeltaPacketTests.cpp', 'Tests/Network/DeltaPacketNativeTests.cpp', 'Tests/Network/DeltaPacketProcessTests.py', 'Tests/Network/DeltaPacketWireProcessTests.py', 'Tests/Network/NativeProcessTests.py', 'Tests/Network/CMakeLists.txt', 'Tests/Network/VerifyHeadlessDependency.py', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', '.github/workflows/cloud-integration.yml', 'Engine/Network/include/Nexora/Network/SnapshotStream.h', 'Engine/Network/src/SnapshotStream.cpp', 'Tests/Network/SnapshotStreamTestData.h', 'Tests/Network/SnapshotStreamTests.cpp', 'Tests/Network/SnapshotStreamNativeHost.h', 'Tests/Network/SnapshotStreamNativeTests.cpp', 'Tests/Network/SnapshotStreamProcessTests.py', 'Tests/Network/SnapshotStreamWireProcessTests.py', 'Tools/Build/VerifyNetworkIntegrationProfiles.py', 'Tests/Network/DatagramPacingTestData.h', 'Tests/Network/DatagramPacingTests.cpp', 'Tests/Network/DatagramPacingWitness.h', 'Tests/Network/DatagramPacingNativeTests.cpp', 'Tests/Network/DatagramPacingProcessTests.py', 'Tests/Network/DatagramPacingWireProcessTests.py', 'Engine/Network/include/Nexora/Network/DatagramCongestion.h', 'Tests/Network/DatagramCongestionTestData.h', 'Tests/Network/DatagramCongestionTests.cpp', 'Tests/Network/DatagramCongestionNativeTests.cpp', 'Tests/Network/DatagramCongestionProcessTests.py', 'Tests/Network/DatagramCongestionWireProcessTests.py', 'Engine/Network/include/Nexora/Network/InterestSnapshot.h', 'Tests/Network/InterestSnapshotTests.cpp', 'Tests/Network/InterestSnapshotCompositionTests.cpp', 'Tests/Network/InterestSnapshotProcessTests.py', 'Engine/Network/include/Nexora/Network/EntityMapping.h', 'Engine/Network/src/EntityMapping.cpp', 'Engine/Network/include/Nexora/Network/Dormancy.h', 'Engine/Network/src/Dormancy.cpp']}},
                'datagram_congestion': {**congestion_proofs,'sdk':message_sdk,'native_network_executed':True,'reliable_only':True,'physical_accepted':False,'production_accepted':False,'full_congestion_accepted':False,'full_networking_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Network/include/Nexora/Network/Replication.h', 'Engine/Network/src/Replication.cpp', 'Engine/Network/include/Nexora/Network/MessageChannel.h', 'Engine/Network/src/MessageChannel.cpp', 'Engine/Network/CMakeLists.txt', 'Engine/Network/include/Nexora/Network/Transport.h', 'Engine/Network/src/Transport.cpp', 'Engine/Network/include/Nexora/Network/DatagramTransport.h', 'Engine/Network/src/DatagramTransport.cpp', 'Engine/Network/include/Nexora/Network/SocketProvider.h', 'Engine/Network/src/SocketProvider.cpp', 'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp', 'Engine/Network/src/NetworkInternal.h', 'Tests/Network/MessageChannelTestData.h', 'Tests/Network/DeltaPacketTestData.h', 'Tests/Network/DeltaPacketTests.cpp', 'Tests/Network/DeltaPacketNativeTests.cpp', 'Tests/Network/DeltaPacketProcessTests.py', 'Tests/Network/DeltaPacketWireProcessTests.py', 'Tests/Network/NativeProcessTests.py', 'Tests/Network/CMakeLists.txt', 'Tests/Network/VerifyHeadlessDependency.py', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', '.github/workflows/cloud-integration.yml', 'Engine/Network/include/Nexora/Network/SnapshotStream.h', 'Engine/Network/src/SnapshotStream.cpp', 'Tests/Network/SnapshotStreamTestData.h', 'Tests/Network/SnapshotStreamTests.cpp', 'Tests/Network/SnapshotStreamNativeHost.h', 'Tests/Network/SnapshotStreamNativeTests.cpp', 'Tests/Network/SnapshotStreamProcessTests.py', 'Tests/Network/SnapshotStreamWireProcessTests.py', 'Tools/Build/VerifyNetworkIntegrationProfiles.py', 'Tests/Network/DatagramPacingTestData.h', 'Tests/Network/DatagramPacingTests.cpp', 'Tests/Network/DatagramPacingWitness.h', 'Tests/Network/DatagramPacingNativeTests.cpp', 'Tests/Network/DatagramPacingProcessTests.py', 'Tests/Network/DatagramPacingWireProcessTests.py', 'Engine/Network/include/Nexora/Network/DatagramCongestion.h', 'Tests/Network/DatagramCongestionTestData.h', 'Tests/Network/DatagramCongestionTests.cpp', 'Tests/Network/DatagramCongestionNativeTests.cpp', 'Tests/Network/DatagramCongestionProcessTests.py', 'Tests/Network/DatagramCongestionWireProcessTests.py']}},
                'datagram_pacing': {**pacing_proofs,'sdk':message_sdk,'native_network_executed':True,'data_only':True,'physical_accepted':False,'production_accepted':False,'adaptive_congestion_accepted':False,'full_networking_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Network/include/Nexora/Network/Replication.h', 'Engine/Network/src/Replication.cpp', 'Engine/Network/include/Nexora/Network/MessageChannel.h', 'Engine/Network/src/MessageChannel.cpp', 'Engine/Network/CMakeLists.txt', 'Engine/Network/include/Nexora/Network/Transport.h', 'Engine/Network/src/Transport.cpp', 'Engine/Network/include/Nexora/Network/DatagramTransport.h', 'Engine/Network/src/DatagramTransport.cpp', 'Engine/Network/include/Nexora/Network/SocketProvider.h', 'Engine/Network/src/SocketProvider.cpp', 'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp', 'Engine/Network/src/NetworkInternal.h', 'Tests/Network/MessageChannelTestData.h', 'Tests/Network/DeltaPacketTestData.h', 'Tests/Network/DeltaPacketTests.cpp', 'Tests/Network/DeltaPacketNativeTests.cpp', 'Tests/Network/DeltaPacketProcessTests.py', 'Tests/Network/DeltaPacketWireProcessTests.py', 'Tests/Network/NativeProcessTests.py', 'Tests/Network/CMakeLists.txt', 'Tests/Network/VerifyHeadlessDependency.py', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', '.github/workflows/cloud-integration.yml', 'Engine/Network/include/Nexora/Network/SnapshotStream.h', 'Engine/Network/src/SnapshotStream.cpp', 'Tests/Network/SnapshotStreamTestData.h', 'Tests/Network/SnapshotStreamTests.cpp', 'Tests/Network/SnapshotStreamNativeHost.h', 'Tests/Network/SnapshotStreamNativeTests.cpp', 'Tests/Network/SnapshotStreamProcessTests.py', 'Tests/Network/SnapshotStreamWireProcessTests.py', 'Tools/Build/VerifyNetworkIntegrationProfiles.py', 'Tests/Network/DatagramPacingTestData.h', 'Tests/Network/DatagramPacingTests.cpp', 'Tests/Network/DatagramPacingWitness.h', 'Tests/Network/DatagramPacingNativeTests.cpp', 'Tests/Network/DatagramPacingProcessTests.py', 'Tests/Network/DatagramPacingWireProcessTests.py']}},
                'snapshot_stream': {**stream_proofs,'sdk':message_sdk,'native_network_executed':True,'physical_accepted':False,'production_accepted':False,'full_replication_owner_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Network/include/Nexora/Network/Replication.h', 'Engine/Network/src/Replication.cpp', 'Engine/Network/include/Nexora/Network/MessageChannel.h', 'Engine/Network/src/MessageChannel.cpp', 'Engine/Network/CMakeLists.txt', 'Engine/Network/include/Nexora/Network/Transport.h', 'Engine/Network/src/Transport.cpp', 'Engine/Network/include/Nexora/Network/DatagramTransport.h', 'Engine/Network/src/DatagramTransport.cpp', 'Engine/Network/include/Nexora/Network/SocketProvider.h', 'Engine/Network/src/SocketProvider.cpp', 'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp', 'Engine/Network/src/NetworkInternal.h', 'Tests/Network/MessageChannelTestData.h', 'Tests/Network/DeltaPacketTestData.h', 'Tests/Network/DeltaPacketTests.cpp', 'Tests/Network/DeltaPacketNativeTests.cpp', 'Tests/Network/DeltaPacketProcessTests.py', 'Tests/Network/DeltaPacketWireProcessTests.py', 'Tests/Network/NativeProcessTests.py', 'Tests/Network/CMakeLists.txt', 'Tests/Network/VerifyHeadlessDependency.py', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', '.github/workflows/cloud-integration.yml', 'Engine/Network/include/Nexora/Network/SnapshotStream.h', 'Engine/Network/src/SnapshotStream.cpp', 'Tests/Network/SnapshotStreamTestData.h', 'Tests/Network/SnapshotStreamTests.cpp', 'Tests/Network/SnapshotStreamNativeHost.h', 'Tests/Network/SnapshotStreamNativeTests.cpp', 'Tests/Network/SnapshotStreamProcessTests.py', 'Tests/Network/SnapshotStreamWireProcessTests.py', 'Tools/Build/VerifyNetworkIntegrationProfiles.py']}},
                'delta_wire': {**delta_proofs,'sdk':message_sdk,'native_network_executed':True,'headless_dependency_test_passed':True,'physical_accepted':False,'production_accepted':False,'full_replication_owner_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Network/include/Nexora/Network/Replication.h', 'Engine/Network/src/Replication.cpp', 'Engine/Network/include/Nexora/Network/MessageChannel.h', 'Engine/Network/src/MessageChannel.cpp', 'Engine/Network/CMakeLists.txt', 'Engine/Network/include/Nexora/Network/Transport.h', 'Engine/Network/src/Transport.cpp', 'Engine/Network/include/Nexora/Network/DatagramTransport.h', 'Engine/Network/src/DatagramTransport.cpp', 'Engine/Network/include/Nexora/Network/SocketProvider.h', 'Engine/Network/src/SocketProvider.cpp', 'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp', 'Engine/Network/src/NetworkInternal.h', 'Tests/Network/MessageChannelTestData.h', 'Tests/Network/DeltaPacketTestData.h', 'Tests/Network/DeltaPacketTests.cpp', 'Tests/Network/DeltaPacketNativeTests.cpp', 'Tests/Network/DeltaPacketProcessTests.py', 'Tests/Network/DeltaPacketWireProcessTests.py', 'Tests/Network/NativeProcessTests.py', 'Tests/Network/CMakeLists.txt', 'Tests/Network/VerifyHeadlessDependency.py', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', '.github/workflows/cloud-integration.yml']}},
                'message_channel': {'model':message_model,'limits':message_limits,'udp':message_udp,'udp_process':message_udp_process,'dtls':message_dtls,'dtls_process':message_dtls_process,'sdk':message_sdk,'native_network_executed':True,'headless_dependency_test_passed':True,'physical_accepted':False,'production_accepted':False,'full_m5_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Network/include/Nexora/Network/MessageChannel.h', 'Engine/Network/src/MessageChannel.cpp', 'Engine/Network/CMakeLists.txt', 'Engine/Network/include/Nexora/Network/Transport.h', 'Engine/Network/src/Transport.cpp', 'Engine/Network/include/Nexora/Network/DatagramTransport.h', 'Engine/Network/src/DatagramTransport.cpp', 'Engine/Network/include/Nexora/Network/SocketProvider.h', 'Engine/Network/src/SocketProvider.cpp', 'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp', 'Engine/Network/src/NetworkInternal.h', 'Engine/Network/include/Nexora/Network/Replication.h', 'Engine/Network/src/Replication.cpp', 'Tests/Network/MessageChannelTestData.h', 'Tests/Network/MessageChannelTests.cpp', 'Tests/Network/MessageChannelNativeTests.cpp', 'Tests/Network/MessageChannelProcessTests.py', 'Tests/Network/NativeProcessTests.py', 'Tests/Network/CMakeLists.txt', 'Tests/Network/VerifyHeadlessDependency.py', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', '.github/workflows/cloud-integration.yml']}},
                'authored_sync': {'graph':sync_graph,'clocks':sync_clocks,'limits':sync_limits,'state':sync_state,'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Animation/include/Nexora/Animation/SyncGroup.h', 'Engine/Animation/include/Nexora/Animation/Pose.h', 'Engine/Animation/include/Nexora/Animation/CharacterPoseRuntime.h', 'Engine/Animation/include/Nexora/Animation/InertialBlend.h', 'Engine/Animation/include/Nexora/Animation/RootTranslationTrack.h', 'Engine/Animation/include/Nexora/Animation/ClipEvents.h', 'Engine/Animation/include/Nexora/Animation/AdditivePose.h', 'Engine/Animation/src/SyncGroup.cpp', 'Engine/Animation/src/Pose.cpp', 'Engine/Animation/src/CharacterPoseRuntime.cpp', 'Engine/Animation/src/InertialBlend.cpp', 'Engine/Animation/src/RootTranslationTrack.cpp', 'Engine/Animation/src/ClipEvents.cpp', 'Engine/Animation/src/AdditivePose.cpp', 'Engine/Animation/CMakeLists.txt', 'Engine/AnimationIntegration/include/Nexora/AnimationIntegration/AuthoredCharacterPlayer.h', 'Engine/AnimationIntegration/src/AuthoredCharacterPlayer.cpp', 'Engine/AnimationIntegration/include/Nexora/AnimationIntegration/AuthoredCharacterStateMachine.h', 'Engine/AnimationIntegration/src/AuthoredCharacterStateMachine.cpp', 'Engine/AnimationIntegration/CMakeLists.txt', 'Engine/Runtime/include/Nexora/Runtime/GameplaySimulation.h', 'Engine/Runtime/src/GameplaySimulation.cpp', 'Tests/Runtime/AuthoredCharacterSyncTests.cpp', 'Tests/Runtime/CMakeLists.txt', 'Tools/Build/VerifyAnimationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json']}},
                'media_av': {'graph':media_av_graph,'cpu':media_av_cpu,'limits':media_av_limits,'jobs':media_av_jobs,'http':media_av_http,'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/MediaDecoder/include/Nexora/MediaDecoder/Av.h', 'Engine/MediaDecoder/include/Nexora/MediaDecoder/Decoder.h', 'Engine/MediaDecoder/include/Nexora/MediaDecoder/Audio.h', 'Engine/MediaDecoder/src/Av.cpp', 'Engine/MediaDecoder/src/Decoder.cpp', 'Engine/MediaDecoder/src/Audio.cpp', 'Engine/MediaDecoder/src/TrackDecode.h', 'Engine/MediaDecoder/src/SegmentInput.h', 'Engine/MediaDecoder/CMakeLists.txt', 'Engine/MediaStreaming/include/Nexora/MediaStreaming/Streaming.h', 'Engine/MediaStreaming/src/Http.cpp', 'Engine/MediaStreaming/src/Manifest.cpp', 'Engine/MediaStreaming/src/Streaming.cpp', 'Engine/MediaStreaming/CMakeLists.txt', 'Engine/Runtime/include/Nexora/Runtime/GameplayAudio.h', 'Engine/Runtime/src/GameplayAudio.cpp', 'Engine/Runtime/include/Nexora/Runtime/Presentation.h', 'Engine/Runtime/src/Presentation.cpp', 'Engine/Runtime/include/Nexora/Runtime/PresentationV2.h', 'Engine/Runtime/src/PresentationV2.cpp', 'Engine/Core/include/Nexora/Core/JobSystem.h', 'Engine/Core/src/JobSystem.cpp', 'Engine/Core/include/Nexora/Core/Cancellation.h', 'Tests/MediaDecoder/AvTests.cpp', 'Tests/MediaDecoder/GenerateAvFixtures.py', 'Tests/MediaDecoder/HttpPipeline.py', 'Tests/MediaDecoder/CMakeLists.txt', 'Tests/MediaDecoder/DecoderTests.cpp', 'Tests/MediaDecoder/AudioTests.cpp', 'Tests/MediaDecoder/GenerateFixtures.py', 'Tests/MediaDecoder/GenerateAudioFixtures.py', 'Tools/Build/VerifyMediaDecoderProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json']}},
                'audio_auxiliary_fade': {'graph':auxiliary_fade_graph,'signal':auxiliary_fade_signal,'limits':auxiliary_fade_limits,'runtime':auxiliary_fade_runtime,'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m9_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/AudioPlayback/include/Nexora/AudioPlayback/AudioPlayback.h', 'Engine/AudioPlayback/src/AudioPlayback.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Dsp.h', 'Engine/AudioPlayback/src/Dsp.cpp', 'Engine/AudioPlayback/src/Auxiliary.h', 'Engine/AudioPlayback/src/Auxiliary.cpp', 'Engine/AudioPlayback/src/Fade.h', 'Engine/AudioPlayback/src/Fade.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Preparation.h', 'Engine/AudioPlayback/src/Preparation.cpp', 'Engine/AudioPlayback/src/Convolution.h', 'Engine/AudioPlayback/src/Convolution.cpp', 'Engine/AudioPlayback/include/Nexora/AudioPlayback/Impulse.h', 'Engine/AudioPlayback/src/Impulse.cpp', 'Engine/AudioPlayback/CMakeLists.txt', 'Engine/Runtime/include/Nexora/Runtime/GameplayAudio.h', 'Engine/Runtime/src/GameplayAudio.cpp', 'Engine/Runtime/include/Nexora/Runtime/Wave.h', 'Engine/Runtime/src/Wave.cpp', 'Tests/AudioPlayback/DspTests.cpp', 'Tests/AudioPlayback/AuxiliaryFadeTests.cpp', 'Tests/AudioPlayback/AuxiliaryTests.cpp', 'Tests/AudioPlayback/FadeTests.cpp', 'Tests/AudioPlayback/CMakeLists.txt', 'Tools/Build/VerifyAudioPlaybackProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json']}},
                'character_authority': {'graph':authority_graph,'model':authority_model,'limits':authority_limits,'udp':authority_udp,'dtls':authority_dtls,'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m6_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/NetworkIntegration/include/Nexora/NetworkIntegration/CharacterPrediction.h', 'Engine/NetworkIntegration/src/CharacterPrediction.cpp', 'Engine/NetworkIntegration/CMakeLists.txt', 'Engine/Network/include/Nexora/Network/Prediction.h', 'Engine/Network/src/Prediction.cpp', 'Engine/Network/include/Nexora/Network/DatagramTransport.h', 'Engine/Network/src/DatagramTransport.cpp', 'Engine/Network/src/NativeSocketProvider.cpp', 'Engine/Network/src/DtlsSocket.cpp', 'Engine/Network/src/Transport.cpp', 'Engine/Network/src/SocketProvider.cpp', 'Engine/Network/include/Nexora/Network/Transport.h', 'Engine/Network/include/Nexora/Network/SocketProvider.h', 'Engine/Network/src/NetworkInternal.h', 'Engine/Network/CMakeLists.txt', 'Engine/Runtime/include/Nexora/Runtime/GameplaySimulation.h', 'Engine/Runtime/src/GameplaySimulation.cpp', 'Engine/Runtime/CMakeLists.txt', 'Tests/Runtime/CharacterAuthorityTests.cpp', 'Tests/Runtime/CharacterPredictionTests.cpp', 'Tests/Runtime/CMakeLists.txt', 'Tests/Network/CMakeLists.txt', 'Tools/Build/VerifyNetworkIntegrationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json']}},
                'navmesh_revisions': {'graph':revisions_graph,'model':revisions_model,'limits':revisions_limits,'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m7_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/AIIntegration/include/Nexora/AIIntegration/NavMeshCellStreamer.h', 'Engine/AIIntegration/src/NavMeshCellStreamer.cpp', 'Engine/AIIntegration/include/Nexora/AIIntegration/NavMeshCharacterFollower.h', 'Engine/AIIntegration/src/NavMeshCharacterFollower.cpp', 'Engine/AIIntegration/include/Nexora/AIIntegration/NavMeshCharacterNavigation.h', 'Engine/AIIntegration/src/NavMeshCharacterNavigation.cpp', 'Engine/AIIntegration/CMakeLists.txt', 'Engine/AI/include/Nexora/AI/NavMeshStreaming.h', 'Engine/AI/src/NavMeshStreaming.cpp', 'Engine/AI/src/NavMeshFunnel.cpp', 'Engine/AI/src/NavMeshRoutes.cpp', 'Engine/AI/src/NavMeshBlockers.h', 'Engine/AI/src/NavMeshBlockers.cpp', 'Engine/AI/include/Nexora/AI/AI.h', 'Engine/AI/src/AI.cpp', 'Engine/AI/CMakeLists.txt', 'Engine/Core/include/Nexora/Core/JobSystem.h', 'Engine/Core/src/JobSystem.cpp', 'Engine/Core/include/Nexora/Core/Cancellation.h', 'Engine/Runtime/include/Nexora/Runtime/LargeWorld.h', 'Engine/Runtime/src/LargeWorld.cpp', 'Engine/Runtime/include/Nexora/Runtime/GameplaySimulation.h', 'Engine/Runtime/src/GameplaySimulation.cpp', 'Tests/Runtime/NavMeshRevisionTests.cpp', 'Tests/Runtime/NavMeshCellStreamerTests.cpp', 'Tests/Runtime/NavMeshCharacterFollowerTests.cpp', 'Tests/Runtime/CMakeLists.txt', 'Tools/Build/VerifyAINavigationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json']}},
                'observed_character': {'graph':observed_graph,'replay':observed_replay,'limits':observed_limits,'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/MotionMatching/include/Nexora/MotionMatching/MotionFeatureBaker.h', 'Engine/MotionMatching/src/MotionFeatureBaker.cpp', 'Engine/MotionMatching/include/Nexora/MotionMatching/MotionMatching.h', 'Engine/MotionMatching/src/MotionMatching.cpp', 'Engine/MotionMatching/CMakeLists.txt', 'Engine/Animation/include/Nexora/Animation/CharacterPoseRuntime.h', 'Engine/Animation/src/CharacterPoseRuntime.cpp', 'Engine/Animation/include/Nexora/Animation/Pose.h', 'Engine/Animation/src/Pose.cpp', 'Engine/Animation/include/Nexora/Animation/RootTranslationTrack.h', 'Engine/Animation/src/RootTranslationTrack.cpp', 'Engine/PoseSearch/include/Nexora/PoseSearch/PoseSearch.h', 'Engine/PoseSearch/src/PoseSearch.cpp', 'Engine/PoseSearch/CMakeLists.txt', 'Engine/MotionMatchingIntegration/include/Nexora/MotionMatchingIntegration/CharacterRuntime.h', 'Engine/MotionMatchingIntegration/src/CharacterRuntime.cpp', 'Engine/MotionMatchingIntegration/CMakeLists.txt', 'Tests/MotionMatching/MotionFeatureBakerTests.cpp', 'Tests/MotionMatching/MotionFeatureCharacterTests.cpp', 'Tests/MotionMatching/CMakeLists.txt', 'Tools/Build/VerifyMotionMatchingProfiles.py', 'Tools/Build/VerifyMotionMatchingIntegrationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tools/Hardening/GpuSkinningAcceptance.json', '.github/workflows/gpu-skinning.yml', 'Tests/MotionMatching/MotionFeaturePacketTests.cpp', 'Tools/Build/VerifyMotionFeaturePacket.py', 'Tests/MotionMatching/MotionFeatureObserverTests.cpp', 'Tests/MotionMatching/ObservedCharacterTests.cpp']}},
                'motion_feature_observer': {'model':observer_model,'limits':observer_limits,'character':observer_character,'graph':motion_bake_graph,'native_cpu_executed':args.profile=='client','character_cpu_executed':args.profile=='client','physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/MotionMatching/include/Nexora/MotionMatching/MotionFeatureBaker.h', 'Engine/MotionMatching/src/MotionFeatureBaker.cpp', 'Engine/MotionMatching/include/Nexora/MotionMatching/MotionMatching.h', 'Engine/MotionMatching/src/MotionMatching.cpp', 'Engine/MotionMatching/CMakeLists.txt', 'Engine/Animation/include/Nexora/Animation/CharacterPoseRuntime.h', 'Engine/Animation/src/CharacterPoseRuntime.cpp', 'Engine/Animation/include/Nexora/Animation/Pose.h', 'Engine/Animation/src/Pose.cpp', 'Engine/Animation/include/Nexora/Animation/RootTranslationTrack.h', 'Engine/Animation/src/RootTranslationTrack.cpp', 'Engine/PoseSearch/include/Nexora/PoseSearch/PoseSearch.h', 'Engine/PoseSearch/src/PoseSearch.cpp', 'Engine/PoseSearch/CMakeLists.txt', 'Engine/MotionMatchingIntegration/include/Nexora/MotionMatchingIntegration/CharacterRuntime.h', 'Engine/MotionMatchingIntegration/src/CharacterRuntime.cpp', 'Engine/MotionMatchingIntegration/CMakeLists.txt', 'Tests/MotionMatching/MotionFeatureBakerTests.cpp', 'Tests/MotionMatching/MotionFeatureCharacterTests.cpp', 'Tests/MotionMatching/CMakeLists.txt', 'Tools/Build/VerifyMotionMatchingProfiles.py', 'Tools/Build/VerifyMotionMatchingIntegrationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tools/Hardening/GpuSkinningAcceptance.json', '.github/workflows/gpu-skinning.yml', 'Tests/MotionMatching/MotionFeaturePacketTests.cpp', 'Tools/Build/VerifyMotionFeaturePacket.py', 'Tests/MotionMatching/MotionFeatureObserverTests.cpp']}},
                'motion_feature_packet': {'model':packet_model,'limits':packet_limits,'process':packet_process,'character':packet_character,'graph':motion_bake_graph,'native_cpu_executed':args.profile=='client','character_cpu_executed':args.profile=='client','physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/MotionMatching/include/Nexora/MotionMatching/MotionFeatureBaker.h', 'Engine/MotionMatching/src/MotionFeatureBaker.cpp', 'Engine/MotionMatching/include/Nexora/MotionMatching/MotionMatching.h', 'Engine/MotionMatching/src/MotionMatching.cpp', 'Engine/MotionMatching/CMakeLists.txt', 'Engine/Animation/include/Nexora/Animation/CharacterPoseRuntime.h', 'Engine/Animation/src/CharacterPoseRuntime.cpp', 'Engine/Animation/include/Nexora/Animation/Pose.h', 'Engine/Animation/src/Pose.cpp', 'Engine/Animation/include/Nexora/Animation/RootTranslationTrack.h', 'Engine/Animation/src/RootTranslationTrack.cpp', 'Engine/PoseSearch/include/Nexora/PoseSearch/PoseSearch.h', 'Engine/PoseSearch/src/PoseSearch.cpp', 'Engine/PoseSearch/CMakeLists.txt', 'Engine/MotionMatchingIntegration/include/Nexora/MotionMatchingIntegration/CharacterRuntime.h', 'Engine/MotionMatchingIntegration/src/CharacterRuntime.cpp', 'Engine/MotionMatchingIntegration/CMakeLists.txt', 'Tests/MotionMatching/MotionFeatureBakerTests.cpp', 'Tests/MotionMatching/MotionFeatureCharacterTests.cpp', 'Tests/MotionMatching/CMakeLists.txt', 'Tools/Build/VerifyMotionMatchingProfiles.py', 'Tools/Build/VerifyMotionMatchingIntegrationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tools/Hardening/GpuSkinningAcceptance.json', '.github/workflows/gpu-skinning.yml', 'Tests/MotionMatching/MotionFeaturePacketTests.cpp', 'Tools/Build/VerifyMotionFeaturePacket.py']}},
                'motion_feature_bake': {'graph':motion_bake_graph,'model':motion_bake,'limits':motion_bake_limits,'character':motion_bake_character,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/MotionMatching/include/Nexora/MotionMatching/MotionFeatureBaker.h', 'Engine/MotionMatching/src/MotionFeatureBaker.cpp', 'Engine/MotionMatching/include/Nexora/MotionMatching/MotionMatching.h', 'Engine/MotionMatching/src/MotionMatching.cpp', 'Engine/MotionMatching/CMakeLists.txt', 'Engine/Animation/include/Nexora/Animation/CharacterPoseRuntime.h', 'Engine/Animation/src/CharacterPoseRuntime.cpp', 'Engine/Animation/include/Nexora/Animation/Pose.h', 'Engine/Animation/src/Pose.cpp', 'Engine/Animation/include/Nexora/Animation/RootTranslationTrack.h', 'Engine/Animation/src/RootTranslationTrack.cpp', 'Engine/PoseSearch/include/Nexora/PoseSearch/PoseSearch.h', 'Engine/PoseSearch/src/PoseSearch.cpp', 'Engine/PoseSearch/CMakeLists.txt', 'Engine/MotionMatchingIntegration/include/Nexora/MotionMatchingIntegration/CharacterRuntime.h', 'Engine/MotionMatchingIntegration/src/CharacterRuntime.cpp', 'Engine/MotionMatchingIntegration/CMakeLists.txt', 'Tests/MotionMatching/MotionFeatureBakerTests.cpp', 'Tests/MotionMatching/MotionFeatureCharacterTests.cpp', 'Tests/MotionMatching/CMakeLists.txt', 'Tools/Build/VerifyMotionMatchingProfiles.py', 'Tools/Build/VerifyMotionMatchingIntegrationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tools/Hardening/GpuSkinningAcceptance.json', '.github/workflows/gpu-skinning.yml']}},
                'compressed_root_translation': {'graph':authored_graph,'model':compressed_root,'character':compressed_root_character,
                   'native_cpu_executed':args.profile=='client','character_cpu_executed':args.profile=='client',
                   'physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in ['Engine/Animation/include/Nexora/Animation/Pose.h', 'Engine/Animation/src/Pose.cpp', 'Engine/Animation/include/Nexora/Animation/RootTranslationTrack.h', 'Engine/Animation/src/RootTranslationTrack.cpp', 'Engine/Animation/include/Nexora/Animation/RootTranslationWarp.h', 'Engine/Animation/src/RootTranslationWarp.cpp', 'Engine/Animation/CMakeLists.txt', 'Engine/AnimationIntegration/include/Nexora/AnimationIntegration/AuthoredCharacterPlayer.h', 'Engine/AnimationIntegration/src/AuthoredCharacterPlayer.cpp', 'Engine/AnimationIntegration/include/Nexora/AnimationIntegration/AuthoredCharacterStateMachine.h', 'Engine/AnimationIntegration/src/AuthoredCharacterStateMachine.cpp', 'Engine/AnimationIntegration/CMakeLists.txt', 'Tests/Animation/CompressedRootTranslationTests.cpp', 'Tests/Animation/CMakeLists.txt', 'Tests/Runtime/CompressedRootCharacterTests.cpp', 'Tests/Runtime/CMakeLists.txt', 'Tools/Build/VerifyAnimationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json']}},
                'authored_layers': {'graph':layer_graph,'model':layer_model,'limits':layer_limits,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in [
                       'Engine/AnimationIntegration/include/Nexora/AnimationIntegration/AuthoredCharacterPlayer.h',
                       'Engine/AnimationIntegration/src/AuthoredCharacterPlayer.cpp',
                       'Engine/AnimationIntegration/include/Nexora/AnimationIntegration/AuthoredCharacterStateMachine.h',
                       'Engine/AnimationIntegration/src/AuthoredCharacterStateMachine.cpp',
                       'Engine/Animation/include/Nexora/Animation/AdditivePose.h','Engine/Animation/src/AdditivePose.cpp',
                       'Tests/Runtime/AuthoredCharacterLayerTests.cpp','Tests/Runtime/CMakeLists.txt','Tools/Build/VerifyAnimationProfiles.py']}},
                'animation_state': {'graph':state_graph,'model':state_model,'limits':state_limits,'policy':state_policy,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in [
                       'Engine/AnimationIntegration/include/Nexora/AnimationIntegration/AuthoredCharacterStateMachine.h',
                       'Engine/AnimationIntegration/src/AuthoredCharacterStateMachine.cpp',
                       'Engine/AnimationIntegration/include/Nexora/AnimationIntegration/AuthoredCharacterPlayer.h',
                       'Engine/AnimationIntegration/src/AuthoredCharacterPlayer.cpp','Engine/AnimationIntegration/CMakeLists.txt',
                       'Tests/Runtime/AuthoredCharacterStateMachineTests.cpp','Tests/Runtime/CMakeLists.txt','Tools/Build/VerifyAnimationProfiles.py']}},
               'authored_character': {'graph' :authored_graph,'player':authored_player,'limits':authored_limits,
                   'native_cpu_executed':args.profile=='client','physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:hashlib.sha256((ROOT/path).read_bytes()).hexdigest() for path in [
                       'Engine/AnimationIntegration/include/Nexora/AnimationIntegration/AuthoredCharacterPlayer.h',
                       'Engine/AnimationIntegration/src/AuthoredCharacterPlayer.cpp','Engine/AnimationIntegration/CMakeLists.txt',
                       'Tests/Runtime/AuthoredCharacterPlayerTests.cpp','Tests/Runtime/CMakeLists.txt','Tools/Build/VerifyAnimationProfiles.py',
                       'Engine/Animation/src/CharacterPoseRuntime.cpp','Engine/Animation/src/RootTranslationTrack.cpp',
                       'Engine/Animation/src/ClipEvents.cpp']}},
               'additive_pose': {'graph':additive_graph,'model':additive_model,'character':additive_character,
                    'native_cpu_executed':args.profile == 'client','gpu_additive_executed':False,
                    'source_sha256': {path:hashlib.sha256((ROOT / path).read_bytes()).hexdigest() for path in [
                        'Engine/Animation/include/Nexora/Animation/AdditivePose.h','Engine/Animation/src/AdditivePose.cpp',
                        'Engine/Animation/CMakeLists.txt','Tools/Build/VerifyAnimationProfiles.py',
                        'Tests/Animation/AdditivePoseTests.cpp','Tests/Animation/CMakeLists.txt',
                        'Tests/Runtime/AdditiveCharacterRuntimeTests.cpp','Tests/Runtime/CMakeLists.txt']}}}
    temporary = output / (args.profile + '.tmp')
    temporary.write_text(json.dumps(summary, sort_keys=True) + '\n')
    os.replace(temporary, output / (args.profile + '.json'))
    print(json.dumps(summary, sort_keys=True))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--profile', choices=('client', 'headless'), required=True)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--link-mode', choices=('Modular', 'Monolithic'), required=True)
    parser.add_argument('--source-sha', required=True)
    run(parser.parse_args())
