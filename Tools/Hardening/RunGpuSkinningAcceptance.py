"""Exact-source manual native skinning / offline Metal acceptance; never a local preflight."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]


def require(value, message):
    if not value:
        raise ValueError(message)


def clean_source(expected):
    require(re.fullmatch('[0-9a-f]{40}', expected), 'immutable source required')
    subprocess.run(['git', '-C', str(ROOT), 'diff', 'HEAD', '--quiet'], check=True)
    actual = subprocess.check_output(['git', '-C', str(ROOT), 'rev-parse', 'HEAD'], text=True).strip()
    require(actual == expected, 'source changed')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def cpu_compiler_identity(build, cache):
    metadata = list((build / 'CMakeFiles').glob('*/CMakeCXXCompiler.cmake'))
    require(len(metadata) == 1, 'missing/ambiguous actual C++ compiler metadata')
    text = metadata[0].read_text()
    values = {}
    for name in ['CMAKE_CXX_COMPILER_ID', 'CMAKE_CXX_COMPILER_VERSION']:
        matches = re.findall(r'set\(' + name + r' "([^"\n]+)"\)', text)
        require(len(matches) == 1, 'missing actual compiler field: ' + name)
        values[name] = matches[0]
    compiler = Path(cache['CMAKE_CXX_COMPILER']).resolve(strict=True)
    probe = subprocess.run([str(compiler)] + ([] if sys.platform == 'win32' else ['--version']),
                           capture_output=True, text=True, timeout=30)
    require(probe.returncode in ([0, 2] if sys.platform == 'win32' else [0]),
            'actual C++ compiler identity probe failed')
    version = probe.stdout + probe.stderr
    vendor = {'GNU': 'Free Software Foundation', 'Clang': 'clang',
              'AppleClang': 'Apple clang', 'MSVC': 'Microsoft'}
    identity = values['CMAKE_CXX_COMPILER_ID']
    require(identity in vendor and vendor[identity] in version and
            '.'.join(values['CMAKE_CXX_COMPILER_VERSION'].split('.')[:2]) in version,
            'actual compiler probe disagrees with configured compiler identity/version')
    (build / 'skinning-acceptance/cpu-compiler.cmake').write_bytes(metadata[0].read_bytes())
    return dict(id=identity, version=values['CMAKE_CXX_COMPILER_VERSION'],
                driver=compiler.name, driver_sha256=digest(compiler),
                metadata_sha256=digest(metadata[0]), probe_exit=probe.returncode,
                probe=version.strip())


def run(args):
    clean_source(args.source_sha)
    recipe_path = ROOT / 'Tools/Hardening/GpuSkinningAcceptance.json'
    complete_recipe = json.loads(recipe_path.read_text())
    recipe = complete_recipe['profiles'][args.role]
    build = args.build.resolve(strict=True)
    cache = {}
    for line in (build / 'CMakeCache.txt').read_text().splitlines():
        if line.startswith(('#', '//')) or '=' not in line or ':' not in line.split('=', 1)[0]:
            continue
        key, value = line.split('=', 1)
        cache[key.split(':', 1)[0]] = value
    require(Path(cache['CMAKE_HOME_DIRECTORY']).resolve() == ROOT, 'foreign source tree')
    require(cache.get('NEXORA_LINK_MODE') == args.link_mode and cache.get('CMAKE_BUILD_TYPE') == 'Development', 'configured profile mismatch')
    for key, value in recipe['cache'].items():
        require(cache.get(key) == value, 'missing required feature: ' + key)
    require((args.role == 'metal-compile') == (sys.platform == 'darwin'), 'host role mismatch')
    output = build / 'skinning-acceptance'
    output.mkdir(exist_ok=True)
    sdk = json.loads((output / 'sdk.json').read_text())
    require(sdk['slang_version'] == '2026.18' and sdk['gpu_execution'] is False, 'missing SDK identity')
    shaders = {}
    pose_shaders = {}
    palette_shaders = {}
    blend_shaders = {}
    additive_shaders = {}
    kinds = ['spv', 'metal'] + (['dxil'] if sys.platform == 'win32' else [])
    if args.role == 'metal-compile':
        kinds += ['air']
    for stem, destination in [('ComputeSkinning',shaders),('ComputePoseSampling',pose_shaders),('ComputePosePalette',palette_shaders),('ComputePoseBlend',blend_shaders),('ComputePoseAdditive',additive_shaders)]:
        for kind in kinds:
            path = build / 'Shaders' / (stem + '.' + kind)
            data = path.read_bytes()
            require(len(data) > 20, 'missing/empty skinning artifact: ' + kind)
            if kind == 'spv':
                require(data[:4] == b'\x03\x02\x23\x07', 'invalid SPIR-V container')
            if kind == 'dxil':
                require(data[:4] == b'DXBC', 'invalid DXIL container')
            if kind == 'metal':
                require('computeMain' in data.decode() and 'isfinite' in data.decode(), 'missing MSL entry/finite guards')
            destination[kind] = {'bytes': len(data), 'sha256': digest(path)}
    registry = json.loads(subprocess.check_output(['ctest', '--test-dir', str(build), '--show-only=json-v1'], text=True))
    registered = [test['name'] for test in registry['tests']]
    required = recipe['tests']
    require(all(registered.count(name) == 1 for name in required), 'missing/duplicate required test')
    report = output / 'tests.xml'
    expression = '^(' + '|'.join(re.escape(name) for name in required) + ')$'
    subprocess.run(['ctest', '--test-dir', str(build), '--output-on-failure', '--no-tests=error',
                    '--parallel', '2', '-R', expression, '--output-junit', str(report)], check=True, timeout=1200)
    tree = ET.parse(report).getroot()
    cases = list(tree.iter('testcase'))
    require(len(cases) == len(required) and {c.get('name') for c in cases} == set(required), 'JUnit set mismatch')
    require(not any(list(tree.iter(tag)) for tag in ['skipped', 'failure', 'error']), 'required test skipped or failed')
    native = None
    if args.role == 'native':
        case = next(c for c in cases if c.get('name') == 'gpu_skinning.native_compute')
        lines = [line for line in (case.findtext('system-out') or '').splitlines() if line.startswith('GPU_SKINNING_NATIVE ')]
        require(len(lines) == 1, 'missing actual native result')
        native = {k: int(v) for k, v in (field.split('=', 1) for field in lines[0].split()[1:])}
        require(native['backend'] == (1 if sys.platform == 'win32' else 2) and native['software'] == 1,
                'required actual native software backend mismatch')
        require(native['oracle_cases'] == 7 and native['guard_cases'] == 6 and native['dispatches'] >= 13, 'incomplete GPU oracle/guard execution')
    pose_packet = next(c for c in cases if c.get('name') == 'gpu_skinning.pose_packet')
    require('GPU_POSE_PACKET compressed_bytes=1 owning=1 frame_bounds=1 cap256=1 baseline=1 validation_refuses=1' in
            (pose_packet.findtext('system-out') or ''), 'missing pose packet proof')
    pose_native = None
    if args.role == 'native':
        case = next(c for c in cases if c.get('name') == 'gpu_skinning.pose_native')
        lines = [line for line in (case.findtext('system-out') or '').splitlines() if line.startswith('GPU_POSE_NATIVE ')]
        require(len(lines) == 1, 'missing actual GPU pose result')
        pose_native = {k:int(v) for k,v in (field.split('=',1) for field in lines[0].split()[1:])}
        require(pose_native['backend'] == (1 if sys.platform == 'win32' else 2) and pose_native['software'] == 1,
                'actual pose software backend mismatch')
        require(pose_native['oracle_cases'] == 40 and pose_native['guard_cases'] == 12 and pose_native['dispatches'] >= 52,
                'incomplete pose CPU/native oracle and guard execution')
    animated_packet = next(c for c in cases if c.get('name') == 'gpu_skinning.animated_packet')
    require('GPU_ANIMATED_PACKET topology=1 depth64=1 inverse_bind=1 vertices=1 owning=1 validation_refuses=1' in
            (animated_packet.findtext('system-out') or ''), 'missing animated packet proof')
    animated_native = None
    if args.role == 'native':
        case = next(c for c in cases if c.get('name') == 'gpu_skinning.animated_native')
        lines = [line for line in (case.findtext('system-out') or '').splitlines() if line.startswith('GPU_ANIMATED_NATIVE ')]
        require(len(lines) == 1, 'missing actual animated GPU result')
        animated_native = {k:int(v) for k,v in (field.split('=',1) for field in lines[0].split()[1:])}
        require(animated_native['backend'] == (1 if sys.platform == 'win32' else 2) and animated_native['software'] == 1,
                'actual animated software backend mismatch')
        require(animated_native['oracle_cases'] == 49 and animated_native['guard_cases'] == 13 and animated_native['dispatches'] >= 174 and
                animated_native['three_stage'] == animated_native['gpu_consumer'] == 1,
                'incomplete actual hierarchy/normal/three-stage/lifetime/guard execution')
    blend_packet = next(c for c in cases if c.get('name') == 'gpu_skinning.blend_packet')
    require('GPU_BLEND_PACKET mask256=1 factor=1 owning=1 bounds=1 baseline=1 validation_refuses=1' in
            (blend_packet.findtext('system-out') or ''), 'missing blend packet proof')
    blend_native = None
    if args.role == 'native':
        case = next(c for c in cases if c.get('name') == 'gpu_skinning.blend_native')
        lines = [line for line in (case.findtext('system-out') or '').splitlines() if line.startswith('GPU_BLEND_NATIVE ')]
        require(len(lines) == 1, 'missing actual masked blend GPU result')
        blend_native = {k:int(v) for k,v in (field.split('=',1) for field in lines[0].split()[1:])}
        require(blend_native['backend'] == (1 if sys.platform == 'win32' else 2) and blend_native['software'] == 1,
                'actual blend software backend mismatch')
        require(blend_native['chain_cases'] == 46 and blend_native['guard_cases'] == 15 and blend_native['dispatches'] >= 246 and
                blend_native['five_stage'] == blend_native['endpoint_bits'] == blend_native['gpu_consumer'] == 1,
                'incomplete actual masked nlerp/endpoint/five-stage/lifetime/guard execution')
    sync_packet = next(c for c in cases if c.get('name') == 'gpu_skinning.sync_packet')
    require('GPU_SYNC_PACKET markers=1 phase=1 weights=1 ownership=1 atomic_bind=1 cap=1 preview=1' in
            (sync_packet.findtext('system-out') or ''), 'missing owning synchronized player proof')
    sync_native = None
    if args.role == 'native':
        case = next(c for c in cases if c.get('name') == 'gpu_skinning.sync_native')
        lines = [line for line in (case.findtext('system-out') or '').splitlines() if line.startswith('GPU_SYNC_NATIVE ')]
        require(len(lines) == 1, 'missing actual synchronized GPU player result')
        sync_native = {k:int(v) for k,v in (field.split('=',1) for field in lines[0].split()[1:])}
        require(sync_native['backend'] == (1 if sys.platform == 'win32' else 2) and sync_native['software'] == 1,
                'actual synchronized player software backend mismatch')
        require(sync_native['frames'] == 36 and sync_native['successful_dispatches'] == 180 and
                all(sync_native[k] == 1 for k in ['markers','phase','leader_switch','mask','cpu_vertices','failure_atomic','ownership']),
                'incomplete actual synchronized clock/pose/vertex/failure/lifetime execution')
    def proof(name, prefix):
        case = next(c for c in cases if c.get('name') == name)
        lines = [line for line in (case.findtext('system-out') or '').splitlines() if line.startswith(prefix + ' ')]
        require(len(lines) == 1, 'missing owned retirement proof: ' + name)
        return {k:int(v) for k,v in (field.split('=',1) for field in lines[0].split()[1:])}
    cpu_recipe = complete_recipe['cpu_animation_runtime']
    cpu_proofs = {}
    binaries = {}
    for name, specification in cpu_recipe['proofs'].items():
        actual = proof(name, specification['prefix'])
        require(actual == specification['expected'], 'incomplete CPU animation runtime proof: ' + name)
        cpu_proofs[name] = actual
        if not name.endswith('_process'):
            command = next(test['command'] for test in registry['tests'] if test['name'] == name)
            binary = Path(command[0]).resolve(strict=True)
            binaries[name] = dict(name=binary.name, sha256=digest(binary))
    require(len(cpu_proofs) == 20 and len(binaries) == 10, 'incomplete CPU animation runtime registry')
    cpu_animation_runtime = dict(proofs=cpu_proofs, binaries=binaries,
        native_cpu_executed=True, character_cpu_executed=True,
        allocation_faults_accepted=False, physical_accepted=False, full_m8_accepted=False,
        features={name:cache[name] for name in ['NEXORA_ENABLE_ANIMATION_V2',
            'NEXORA_ENABLE_ANIMATION_RUNTIME_BRIDGE', 'NEXORA_ENABLE_GAMEPLAY_SIMULATION',
            'NEXORA_ENABLE_MOTION_MATCHING_RUNTIME_BRIDGE']},
        compiler=cpu_compiler_identity(build, cache),
        source_sha256={path:digest(ROOT / path) for path in cpu_recipe['source_files']})
    (output / 'cpu-animation-registry.json').write_text(json.dumps(registry, indent=2) + '\n')
    additive_packet=proof('gpu_skinning.additive_packet','GPU_ADDITIVE_PACKET')
    require(additive_packet == {'reference':1,'mask256':1,'ownership':1,'canonical':1,'bounds':1,'validation_refuses':1}, 'incomplete additive packet proof')
    additive_native=additive_owned=None
    if args.role == 'native':
        additive_native=proof('gpu_skinning.additive_native','GPU_ADDITIVE_NATIVE')
        additive_owned=proof('gpu_skinning.additive_owned_native','GPU_ADDITIVE_NATIVE')
        for result in (additive_native,additive_owned):
            require(result == {'backend':1 if sys.platform == 'win32' else 2,'software':1,'chain_cases':58,'guard_cases':18,
                    'five_stage':1,'endpoint_bits':1,'principal_pi':1,'cpu_vertices':1,'gpu_consumer':1}, 'incomplete actual additive CPU/native/guard proof')
        require(proof('gpu_skinning.additive_owned_native','GPU_ADDITIVE_OWNED') ==
                {'submissions':118,'retired':118,'pending':0,'no_submit_wait':1,'oracle_guards':1}, 'incomplete additive owned retirement proof')
    graph_model = proof('renderer.owned_graph_model', 'GRAPH_OWNED_MODEL')
    require(all(graph_model.get(k) == 1 for k in ['cohorts','prefix_wait','pending_owner','graph_teardown','collect',
            'move','retry','destructor','quarantine','errors','cancellation','default_sync','cap64']), 'incomplete deferred graph lifetime/failure model')
    graph_native = None
    if args.role == 'native':
        graph_native = proof('renderer.owned_graph_native', 'GRAPH_OWNED_NATIVE')
        require(graph_native.get('lists') == 72 and graph_native.get('draws') == 144 and graph_native.get('compared_bytes') == 24576 and
                all(graph_native.get(k) == 1 for k in ['owned_serial','owned_parallel','actual_pixels','graph_teardown',
                    'transient_release','no_submit_wait','default_sync']), 'incomplete actual deferred graph pixels/lifetimes')
    graph_gpu_driven = None
    if args.role == 'native':
        graph_gpu_driven = proof('renderer.owned_graph_gpu_driven', 'GRAPH_OWNED_GPU_DRIVEN')
        require(graph_gpu_driven == {'passes':3,'dispatches':2,'indirect':1,'cpu_oracle':1,'raw_waw':1,
                'logical_handoff':1,'no_production_readback':1,'no_submit_wait':1}, 'incomplete actual owned compute/indirect CPU oracle')
    owned_model = proof('renderer.owned_queue_model', 'RHI_OWNED_MODEL')
    require(all(owned_model.get(k) == 1 for k in ['cap64','ownership','prefix','slot_order','no_early_free',
            'preaccept','uncertain_pin','drain','retry','unsupported']), 'incomplete portable ownership/failure model')
    owned_native = None
    if args.role == 'native':
        queue = proof('renderer.owned_submission_native', 'RHI_OWNED_NATIVE')
        require(queue.get('lists') == 96 and all(queue.get(k) == 1 for k in ['cap64','actual_fences','ordered',
                'retired','no_submit_wait','legacy','unknown_wait','cache_bound','teardown']), 'incomplete native ownership/fence execution')
        owned_native = {'queue':queue}
        for name, prefix, count in [('gpu_skinning.owned_native','GPU_SKINNING_OWNED',13),
                ('gpu_skinning.pose_owned_native','GPU_POSE_OWNED',52),
                ('gpu_skinning.sync_owned_native','GPU_SYNC_OWNED',36)]:
            result = proof(name, prefix)
            require(result == {'submissions':count,'retired':count,'pending':0,'no_submit_wait':1,'oracle_guards':1},
                    'incomplete actual owned GPU oracle/guards/retirement: ' + name)
            # Require both the owned counters and the unmodified actual native oracle result.
            baseline = {'GPU_SKINNING_OWNED':('GPU_SKINNING_NATIVE',7,6),
                        'GPU_POSE_OWNED':('GPU_POSE_NATIVE',40,12),
                        'GPU_SYNC_OWNED':('GPU_SYNC_NATIVE',36,180)}[prefix]
            original = proof(name, baseline[0])
            require(original['backend'] == (1 if sys.platform == 'win32' else 2) and original['software'] == 1,
                    'owned mode did not execute required actual native software backend')
            if prefix == 'GPU_SYNC_OWNED':
                require(original['frames'] == baseline[1] and original['successful_dispatches'] == baseline[2] and
                        all(original[k] == 1 for k in ['markers','phase','leader_switch','mask','cpu_vertices','failure_atomic','ownership']),
                        'owned synchronized player oracle incomplete')
            else:
                require(original['oracle_cases'] == baseline[1] and original['guard_cases'] == baseline[2] and
                        original['dispatches'] >= count, 'owned native CPU oracle/guards incomplete')
            owned_native[name] = {'counters':result,'oracle':original}
    metal_sdk_version = (output / 'metal-sdk-version.txt').read_text().strip() if args.role == 'metal-compile' else None
    require(args.role != 'metal-compile' or metal_sdk_version, 'missing actual Apple SDK version')
    clean_source(args.source_sha)
    timeline_model=proof('renderer.native_timeline_model','RHI_NATIVE_TIMELINE_MODEL')
    require(timeline_model == {'default_off': 1, 'validation_refuses': 1, 'no_emulation': 1, 'ownership_model': 1}, 'incomplete native timeline model')
    timeline_native=timeline_graph=timeline_gpu_driven=None
    if args.role == 'native':
        timeline_native=proof('renderer.native_timeline_native','RHI_NATIVE_TIMELINE')
        require(set(timeline_native) == set(['lists', 'cap64', 'native_only', 'monotonic', 'retired', 'no_submit_wait', 'legacy', 'unknown_wait', 'cache_bound', 'teardown', 'no_broad_gate', 'source', 'signals', 'queries', 'waits']), 'unexpected timeline proof fields')
        require(all(timeline_native.get(k)==v for k,v in {'lists': 96, 'cap64': 1, 'native_only': 1, 'monotonic': 1, 'retired': 1, 'no_submit_wait': 1, 'legacy': 1, 'unknown_wait': 1, 'cache_bound': 1, 'teardown': 1, 'no_broad_gate': 1}.items()), 'incomplete native timeline retirement/ownership proof')
        require(timeline_native['source']==(2 if sys.platform=='win32' else 1) and timeline_native['signals']>=98 and timeline_native['queries']>0 and timeline_native['waits']>=5, 'missing actual native timeline signal/query/wait source')
        timeline_graph=proof('renderer.native_timeline_graph','GRAPH_NATIVE_TIMELINE')
        require(timeline_graph == {'lists': 72, 'draws': 144, 'compared_bytes': 24576, 'same_authority': 1, 'owned_serial': 1, 'owned_parallel': 1, 'actual_pixels': 1, 'graph_teardown': 1, 'transient_release': 1, 'no_submit_wait': 1, 'default_sync': 1}, 'incomplete native timeline RenderGraph pixels/lifetimes')
    if args.role == 'native':
        timeline_gpu_driven=proof('renderer.native_timeline_gpu_driven','GRAPH_NATIVE_TIMELINE_GPU_DRIVEN')
        require(timeline_gpu_driven == {'passes': 3, 'dispatches': 2, 'indirect': 1, 'cpu_oracle': 1, 'raw_waw': 1, 'logical_handoff': 1, 'no_production_readback': 1, 'no_submit_wait': 1, 'native_timeline': 1}, 'incomplete actual native timeline compute-to-indirect consumer')
    ordered_model=ordered_native=ordered_gpu_driven=None
    if args.role in ['native','metal-compile']:
        ordered_model=proof('renderer.gpu_ordered_graph_model','GRAPH_GPU_ORDERED_MODEL')
        require(ordered_model == {'cap64': 1, 'admission': 1, 'no_prefix_wait': 1, 'dependencies': 1, 'serial_parallel': 1, 'lifetime': 1, 'retry': 1, 'cancellation': 1, 'errors': 1, 'default_preserved': 1}, 'incomplete GPU ordered graph model')
    if args.role == 'native':
        ordered_native=proof('renderer.gpu_ordered_graph_native','GRAPH_GPU_ORDERED_NATIVE')
        require(ordered_native == {'lists': 72, 'draws': 144, 'compared_bytes': 24576, 'no_prefix_wait': 1, 'serial_parallel': 1, 'actual_pixels': 1, 'graph_teardown': 1, 'transient_release': 1, 'default_sync': 1}, 'incomplete actual GPU ordered graph native')
        ordered_gpu_driven=proof('renderer.gpu_ordered_graph_gpu_driven','GRAPH_GPU_ORDERED_GPU_DRIVEN')
        require(ordered_gpu_driven == {'passes': 3, 'dispatches': 2, 'indirect': 1, 'cpu_oracle': 1, 'raw_waw': 1, 'logical_handoff': 1, 'no_production_readback': 1, 'no_prefix_wait': 1}, 'incomplete actual GPU ordered graph gpu_driven')
    pool_model=pool_native=None
    if args.role in ['native','metal-compile']:
        pool_model=proof('renderer.texture_pool_model','GRAPH_TEXTURE_POOL_MODEL')
        require(pool_model == {'cap64': 1, 'bytes': 1, 'exact_key': 1, 'pending_lease': 1, 'collect': 1, 'thread': 1, 'facade': 1, 'trim_retry': 1, 'errors': 1, 'quarantine': 1, 'admission': 1}, 'incomplete completed texture lease model')
    if args.role == 'native':
        pool_native=proof('renderer.texture_pool_native','GRAPH_TEXTURE_POOL_NATIVE')
        require(pool_native == {'lists': 192, 'draws': 48, 'compared_bytes': 65536, 'allocations': 8, 'cache_hits': 56, 'states': 1, 'frame_pixels': 1, 'owner_collect': 1, 'trim': 1, 'no_prefix_wait': 1, 'default_off': 1}, 'incomplete actual pooled native pixels/lifetimes')
    lifetime_model=lifetime_native=None
    if args.role in ['native','metal-compile']:
        lifetime_model=proof('renderer.transient_lifetime_model','GRAPH_TRANSIENT_LIFETIME_MODEL')
        require(lifetime_model == {'intervals': 1, 'overlap': 1, 'exact_key': 1, 'reversed_ids': 1, 'physical_conflicts': 1, 'independent_workers': 1, 'unique_owner': 1, 'collect_retry': 1, 'errors_cancel': 1, 'cpu_wait': 1, 'quarantine': 1, 'immutable_default': 1, 'unused': 1}, 'incomplete logical transient interval/physical owner model')
    if args.role == 'native':
        lifetime_native=proof('renderer.transient_lifetime_native','GRAPH_TRANSIENT_LIFETIME_NATIVE')
        require(lifetime_native == {'lists': 54, 'draws': 96, 'compared_bytes': 73728, 'allocations': 4, 'cache_hits': 4, 'logical': 64, 'reused': 56, 'physical': 2, 'conflict_fallback': 1, 'state': 1, 'pixels': 1, 'scratch': 1, 'default_off': 1, 'owner_retire': 1}, 'incomplete actual transient lifetime native pixel/state/resource proof')
    queue_model=queue_native=queue_graph=None
    if args.role in ['native','metal-compile']:
        queue_model=proof('renderer.native_queue_model','RHI_NATIVE_QUEUE_MODEL')
        require(queue_model == {'default_off': 1, 'requires_timeline': 1, 'validation_refuses': 1, 'no_emulation': 1, 'ownership_model': 1}, 'incomplete native queue default/refusal model')
    if args.role == 'native':
        queue_native=proof('renderer.native_queue_native','RHI_NATIVE_QUEUE')
        queue_graph=proof('renderer.native_queue_graph','GRAPH_NATIVE_QUEUES')
        require(queue_native['supported'] == queue_graph['supported'], 'native queue support disagreement')
        if queue_native['supported']:
            backend=1 if sys.platform=='win32' else 2
            require(queue_native == dict({'supported': 1, 'lists': 96, 'graphics': 48, 'compute': 48, 'gpu_waits': 95, 'monotonic': 1, 'retired': 1, 'no_cpu_wait': 1, 'compute_idle': 1, 'private_graphics': 1, 'legacy': 1, 'teardown': 1, 'default_off': 1},backend=backend), 'incomplete actual queue timeline/prefix/lifetime proof')
            require(queue_graph == dict({'supported': 1, 'passes': 3, 'compute': 2, 'graphics': 1, 'gpu_waits': 1, 'cpu_oracle': 1, 'raw_waw': 1, 'indirect': 1, 'no_production_readback': 1, 'no_prefix_cpu_wait': 1, 'retired': 1},backend=backend), 'incomplete actual distinct-queue compute/indirect CPU oracle')
        else:
            require(sys.platform!='win32' and queue_native == queue_graph == {'supported': 0, 'backend': 2, 'strict_refusal': 1, 'default_off': 1, 'no_emulation': 1}, 'missing strict Vulkan unsupported queue refusal')
    motion_bake_cpu = proof('animation.v2_m8_motion_feature_bake','MOTION_FEATURE_BAKE')
    motion_bake_limits = proof('animation.v2_m8_motion_feature_bake_limits','MOTION_FEATURE_BAKE_LIMITS')
    require(motion_bake_cpu == {'analytic': 1, 'hierarchy': 1, 'query_origin': 1, 'float_time': 1, 'canonical': 1, 'ownership': 1, 'tags': 1, 'loops': 1, 'nonloops': 1, 'one_frame': 1}, 'incomplete actual cross-platform CPU motion feature proof')
    require(motion_bake_limits == {'samples65536': 1, 'joints32': 1, 'horizons16': 1, 'work_quota': 1, 'invalid_schema': 1, 'invalid_assets': 1, 'rollback': 1, 'overflow': 1, 'move': 1, 'clips32': 1}, 'incomplete actual cross-platform CPU motion feature capacity/refusal proof')
    packet_model = proof('animation.v2_m8_motion_feature_packet','MOTION_FEATURE_PACKET')
    require(packet_model == {'codec': 1, 'canonical': 1, 'source_order': 1, 'rig': 1, 'poses': 1, 'root': 1, 'duration': 1, 'loops': 1, 'events': 1, 'bind_rollback': 1, 'ownership': 1, 'loaded_work0': 1}, 'incomplete actual motion feature packet model proof')
    packet_limits = proof('animation.v2_m8_motion_feature_packet_limits','MOTION_FEATURE_PACKET_LIMITS')
    require(packet_limits == {'truncated': 1, 'crc': 1, 'header': 1, 'semantic': 1, 'quotas': 1, 'samples65536': 1, 'source_admission': 1, 'rollback': 1, 'move': 1, 'provenance': 1}, 'incomplete actual motion feature packet limits proof')
    packet_process = proof('animation.v2_m8_motion_feature_packet_process','MOTION_FEATURE_PACKET_PROCESS')
    require(packet_process == {'separate_process': 1, 'filesystem': 1, 'independent_bytes': 1, 'python_crc': 1, 'table_fnv': 1, 'poses_fnv': 1, 'root_fnv': 1, 'loaded_work0': 1, 'corruption_refused': 1}, 'incomplete actual motion feature packet process proof')
    observer_model = proof('animation.v2_m8_motion_feature_observer','MOTION_FEATURE_OBSERVER')
    require(observer_model == {'hierarchy': 1, 'scale_rotation': 1, 'root_origin': 1, 'cadence1024': 1, 'bootstrap': 1, 'zero_time': 1, 'query_view': 1, 'ownership': 1, 'clone': 1, 'reset_tick': 1}, 'incomplete actual motion feature observer model proof')
    observer_limits = proof('animation.v2_m8_motion_feature_observer_limits','MOTION_FEATURE_OBSERVER_LIMITS')
    require(observer_limits == {'rig512': 1, 'joints32': 1, 'horizons16': 1, 'features240': 1, 'source_generation': 1, 'intervals': 1, 'malformed': 1, 'overflow': 1, 'rollback': 1, 'same_tick': 1}, 'incomplete actual motion feature observer limits proof')
    animation_queues = None
    if args.role == 'native':
        animation_queues = {}
        for suite, name, prefix, oracle_keys, expected_compute, expected_graphics in [
                (1, 'skinning', 'GPU_SKINNING_NATIVE', {'oracle_cases':7,'guard_cases':6}, 7, 6),
                (2, 'pose', 'GPU_POSE_NATIVE', {'oracle_cases':40,'guard_cases':12}, 40, 12),
                (3, 'sync', 'GPU_SYNC_NATIVE', {'frames':36,'successful_dispatches':180,'cpu_vertices':1,'failure_atomic':1,'ownership':1}, 36, 0),
                (4, 'additive', 'GPU_ADDITIVE_NATIVE', {'chain_cases':58,'guard_cases':18,'five_stage':1,'endpoint_bits':1,'principal_pi':1,'cpu_vertices':1,'gpu_consumer':1}, 117, 18)]:
            test = 'gpu_skinning.' + name + '_queues_native'
            result = proof(test, 'GPU_ANIMATION_QUEUES')
            require(result.get('suite') == suite and result.get('backend') == (1 if sys.platform=='win32' else 2) and
                    result.get('supported') == queue_native['supported'], 'animation/native queue availability disagreement')
            if result['supported']:
                require(result['compute'] == expected_compute and result['graphics'] == expected_graphics and result['gpu_waits'] > 0 and
                        all(result.get(k)==1 for k in ['no_submit_wait','retired','oracle_guards']), 'incomplete actual animation Compute queue/retirement proof')
                oracle = proof(test, prefix)
                require(oracle['software']==1 and all(oracle.get(k)==v for k,v in oracle_keys.items()), 'incomplete actual queued animation CPU oracle/guards')
            else:
                require(result == dict(suite=suite,supported=0,backend=2,strict_refusal=1,default_off=1,no_emulation=1), 'animation queues must strictly refuse unavailable native execution')
            animation_queues[name] = result
    summary = {'schema_version': 1, 'source_sha': args.source_sha, 'recipe_sha256': digest(recipe_path),
               'role': args.role, 'host': sys.platform, 'link_mode': args.link_mode, 'tests': required,
               'status': 'passed_selected_current_source_profile', 'native_gpu_executed': native is not None,
               'metal_gpu_executed': False, 'metal_shader_compiled_offline': args.role == 'metal-compile',
               'metal_sdk_version': metal_sdk_version, 'physical_performance_accepted': False, 'full_v2_accepted': False,
               'native': native, 'sdk': sdk, 'shader_artifacts': shaders,
               'cpu_animation_runtime': cpu_animation_runtime,
               'motion_feature_observer': {'model':observer_model,'limits':observer_limits,'character':None,'native_cpu_executed':True,'character_cpu_executed':False,'physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:digest(ROOT/path) for path in ['Engine/MotionMatching/include/Nexora/MotionMatching/MotionFeatureBaker.h', 'Engine/MotionMatching/src/MotionFeatureBaker.cpp', 'Engine/MotionMatching/include/Nexora/MotionMatching/MotionMatching.h', 'Engine/MotionMatching/src/MotionMatching.cpp', 'Engine/MotionMatching/CMakeLists.txt', 'Engine/Animation/include/Nexora/Animation/CharacterPoseRuntime.h', 'Engine/Animation/src/CharacterPoseRuntime.cpp', 'Engine/Animation/include/Nexora/Animation/Pose.h', 'Engine/Animation/src/Pose.cpp', 'Engine/Animation/include/Nexora/Animation/RootTranslationTrack.h', 'Engine/Animation/src/RootTranslationTrack.cpp', 'Engine/PoseSearch/include/Nexora/PoseSearch/PoseSearch.h', 'Engine/PoseSearch/src/PoseSearch.cpp', 'Engine/PoseSearch/CMakeLists.txt', 'Engine/MotionMatchingIntegration/include/Nexora/MotionMatchingIntegration/CharacterRuntime.h', 'Engine/MotionMatchingIntegration/src/CharacterRuntime.cpp', 'Engine/MotionMatchingIntegration/CMakeLists.txt', 'Tests/MotionMatching/MotionFeatureBakerTests.cpp', 'Tests/MotionMatching/MotionFeatureCharacterTests.cpp', 'Tests/MotionMatching/CMakeLists.txt', 'Tools/Build/VerifyMotionMatchingProfiles.py', 'Tools/Build/VerifyMotionMatchingIntegrationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tools/Hardening/GpuSkinningAcceptance.json', '.github/workflows/gpu-skinning.yml', 'Tests/MotionMatching/MotionFeaturePacketTests.cpp', 'Tools/Build/VerifyMotionFeaturePacket.py', 'Tests/MotionMatching/MotionFeatureObserverTests.cpp']}},
                'motion_feature_packet': {'model':packet_model,'limits':packet_limits,'process':packet_process,'character':None,'native_cpu_executed':True,'character_cpu_executed':False,'physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:digest(ROOT/path) for path in ['Engine/MotionMatching/include/Nexora/MotionMatching/MotionFeatureBaker.h', 'Engine/MotionMatching/src/MotionFeatureBaker.cpp', 'Engine/MotionMatching/include/Nexora/MotionMatching/MotionMatching.h', 'Engine/MotionMatching/src/MotionMatching.cpp', 'Engine/MotionMatching/CMakeLists.txt', 'Engine/Animation/include/Nexora/Animation/CharacterPoseRuntime.h', 'Engine/Animation/src/CharacterPoseRuntime.cpp', 'Engine/Animation/include/Nexora/Animation/Pose.h', 'Engine/Animation/src/Pose.cpp', 'Engine/Animation/include/Nexora/Animation/RootTranslationTrack.h', 'Engine/Animation/src/RootTranslationTrack.cpp', 'Engine/PoseSearch/include/Nexora/PoseSearch/PoseSearch.h', 'Engine/PoseSearch/src/PoseSearch.cpp', 'Engine/PoseSearch/CMakeLists.txt', 'Engine/MotionMatchingIntegration/include/Nexora/MotionMatchingIntegration/CharacterRuntime.h', 'Engine/MotionMatchingIntegration/src/CharacterRuntime.cpp', 'Engine/MotionMatchingIntegration/CMakeLists.txt', 'Tests/MotionMatching/MotionFeatureBakerTests.cpp', 'Tests/MotionMatching/MotionFeatureCharacterTests.cpp', 'Tests/MotionMatching/CMakeLists.txt', 'Tools/Build/VerifyMotionMatchingProfiles.py', 'Tools/Build/VerifyMotionMatchingIntegrationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tools/Hardening/GpuSkinningAcceptance.json', '.github/workflows/gpu-skinning.yml', 'Tests/MotionMatching/MotionFeaturePacketTests.cpp', 'Tools/Build/VerifyMotionFeaturePacket.py']}},
                'motion_feature_bake': {'model':motion_bake_cpu,'limits':motion_bake_limits,'native_cpu_executed':True,
                   'character_cpu_executed':False,'physical_accepted':False,'full_m8_accepted':False,
                   'source_sha256': {path:digest(ROOT/path) for path in ['Engine/MotionMatching/include/Nexora/MotionMatching/MotionFeatureBaker.h', 'Engine/MotionMatching/src/MotionFeatureBaker.cpp', 'Engine/MotionMatching/include/Nexora/MotionMatching/MotionMatching.h', 'Engine/MotionMatching/src/MotionMatching.cpp', 'Engine/MotionMatching/CMakeLists.txt', 'Engine/Animation/include/Nexora/Animation/CharacterPoseRuntime.h', 'Engine/Animation/src/CharacterPoseRuntime.cpp', 'Engine/Animation/include/Nexora/Animation/Pose.h', 'Engine/Animation/src/Pose.cpp', 'Engine/Animation/include/Nexora/Animation/RootTranslationTrack.h', 'Engine/Animation/src/RootTranslationTrack.cpp', 'Engine/PoseSearch/include/Nexora/PoseSearch/PoseSearch.h', 'Engine/PoseSearch/src/PoseSearch.cpp', 'Engine/PoseSearch/CMakeLists.txt', 'Engine/MotionMatchingIntegration/include/Nexora/MotionMatchingIntegration/CharacterRuntime.h', 'Engine/MotionMatchingIntegration/src/CharacterRuntime.cpp', 'Engine/MotionMatchingIntegration/CMakeLists.txt', 'Tests/MotionMatching/MotionFeatureBakerTests.cpp', 'Tests/MotionMatching/MotionFeatureCharacterTests.cpp', 'Tests/MotionMatching/CMakeLists.txt', 'Tools/Build/VerifyMotionMatchingProfiles.py', 'Tools/Build/VerifyMotionMatchingIntegrationProfiles.py', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/CloudAcceptance.json', 'Config/Modules/modules.json', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tools/Hardening/GpuSkinningAcceptance.json', '.github/workflows/gpu-skinning.yml']}},
               'animation_native_queues': {'proofs':animation_queues,
                   'native_gpu_executed':bool(animation_queues and all(v['supported'] for v in animation_queues.values())),
                   'metal_device_accepted':False,'full_gfx_accepted':False,
                   'source_sha256': {path:digest(ROOT / path) for path in ['Engine/GpuSkinning/src/Skinning.cpp', 'Engine/GpuSkinning/src/PoseSampling.cpp', 'Engine/GpuSkinning/src/AnimatedSkinning.cpp', 'Engine/GpuSkinning/src/SynchronizedSkinning.cpp', 'Engine/GpuSkinning/src/AdditivePose.cpp', 'Engine/GpuSkinning/CMakeLists.txt', 'Tests/GpuSkinning/NativeQueueTestSupport.h', 'Tests/GpuSkinning/SkinningTests.cpp', 'Tests/GpuSkinning/PoseSamplingTests.cpp', 'Tests/GpuSkinning/SynchronizedSkinningTests.cpp', 'Tests/GpuSkinning/AdditivePoseTests.cpp', 'Tests/GpuSkinning/CMakeLists.txt', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tools/Hardening/GpuSkinningAcceptance.json', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h']}},
               'native_queue_handoffs': {'model':queue_model,'native':queue_native,'graph':queue_graph,
                   'native_gpu_executed':bool(queue_native and queue_native['supported']),'metal_device_accepted':False,'full_gfx_accepted':False,'separate_families_accepted':False,
                   'source_sha256': {path:digest(ROOT / path) for path in ['Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h', 'Engine/RHI/src/DeviceFactory.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/src/OwnedCommandQueue.h', 'Engine/RHI/CMakeLists.txt', 'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h', 'Engine/Renderer/src/RenderGraph.cpp', 'Tests/Renderer/OwnedSubmissionTests.cpp', 'Tests/Renderer/DeferredRenderGraphTests.cpp', 'Tests/Renderer/CMakeLists.txt', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
               'transient_lifetimes': {'model':lifetime_model,'native':lifetime_native,
                   'native_gpu_executed':args.role=='native','metal_device_accepted':False,'full_gfx_accepted':False,
                   'source_sha256': {path:digest(ROOT / path) for path in ['Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h', 'Engine/RHI/src/DeviceFactory.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/src/OwnedCommandQueue.h', 'Engine/RHI/CMakeLists.txt', 'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h', 'Engine/Renderer/src/RenderGraph.cpp', 'Tests/Renderer/OwnedSubmissionTests.cpp', 'Tests/Renderer/DeferredRenderGraphTests.cpp', 'Tests/Renderer/CMakeLists.txt', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
               'texture_pool': {'model':pool_model,'native':pool_native,
                   'native_gpu_executed':args.role=='native','metal_device_accepted':False,'full_gfx_accepted':False,
                   'source_sha256': {path:digest(ROOT / path) for path in ['Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h', 'Engine/RHI/src/DeviceFactory.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/src/OwnedCommandQueue.h', 'Engine/RHI/CMakeLists.txt', 'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h', 'Engine/Renderer/src/RenderGraph.cpp', 'Tests/Renderer/OwnedSubmissionTests.cpp', 'Tests/Renderer/DeferredRenderGraphTests.cpp', 'Tests/Renderer/CMakeLists.txt', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
               'gpu_ordered_graph': {'model':ordered_model,'native':ordered_native,'gpu_driven':ordered_gpu_driven,
                   'native_gpu_executed':args.role=='native','metal_device_accepted':False,'full_gfx_accepted':False,
                   'source_sha256': {path:digest(ROOT / path) for path in ['Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h', 'Engine/RHI/src/DeviceFactory.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/src/OwnedCommandQueue.h', 'Engine/RHI/CMakeLists.txt', 'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h', 'Engine/Renderer/src/RenderGraph.cpp', 'Tests/Renderer/OwnedSubmissionTests.cpp', 'Tests/Renderer/DeferredRenderGraphTests.cpp', 'Tests/Renderer/CMakeLists.txt', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
               'native_submission_timeline': {'model':timeline_model,'native':timeline_native,'graph':timeline_graph,'gpu_driven':timeline_gpu_driven,
                   'native_gpu_executed':args.role=='native','metal_device_accepted':False,'full_gfx_accepted':False,
                   'source_sha256': {path:digest(ROOT / path) for path in ['Engine/RHI/include/Nexora/RHI/Device.h', 'Engine/RHI/include/Nexora/RHI/Types.h', 'Engine/RHI/src/DeviceFactory.cpp', 'Engine/RHI/src/VulkanDevice.cpp', 'Engine/RHI/src/D3D12Device.cpp', 'Engine/RHI/src/MetalDevice.mm', 'Engine/RHI/src/OwnedCommandQueue.h', 'Engine/RHI/CMakeLists.txt', 'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h', 'Engine/Renderer/src/RenderGraph.cpp', 'Tests/Renderer/OwnedSubmissionTests.cpp', 'Tests/Renderer/DeferredRenderGraphTests.cpp', 'Tests/Renderer/CMakeLists.txt', 'Config/Modules/modules.json', 'Tools/Hardening/RunCloudAcceptance.py', 'Tools/Hardening/RunGpuSkinningAcceptance.py', 'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
               'owned_graph': {'model':graph_model,'native':graph_native,'gpu_driven':graph_gpu_driven,
                   'source_sha256': {str(path):digest(ROOT / path) for path in [
                       'Engine/Renderer/include/Nexora/Renderer/RenderGraph.h',
                       'Engine/Renderer/src/RenderGraph.cpp','Tests/Renderer/DeferredRenderGraphTests.cpp',
                       'Tests/Renderer/GPUDrivenPipelineTests.cpp']}},
               'owned_submission': {'model':owned_model,'native':owned_native,
                   'physical_accepted':False,'queue_family_separation_accepted':False,
                   'source_sha256': {str(path):digest(ROOT / path) for path in [
                       'Engine/RHI/src/OwnedCommandQueue.h','Engine/RHI/src/VulkanDevice.cpp',
                       'Engine/RHI/src/D3D12Device.cpp','Engine/RHI/src/MetalDevice.mm',
                       'Engine/RHI/include/Nexora/RHI/Device.h','Engine/RHI/include/Nexora/RHI/Types.h',
                       'Tests/Renderer/OwnedSubmissionTests.cpp','Tests/GpuSkinning/SkinningTests.cpp',
                       'Tests/GpuSkinning/PoseSamplingTests.cpp','Tests/GpuSkinning/SynchronizedSkinningTests.cpp',
                       'Engine/GpuSkinning/src/Skinning.cpp','Engine/GpuSkinning/src/PoseSampling.cpp',
                       'Engine/GpuSkinning/src/AnimatedSkinning.cpp']}},
               'synchronized_skinning': {'native':sync_native,
                   'source_sha256':digest(ROOT / 'Engine/GpuSkinning/src/SynchronizedSkinning.cpp'),
                   'header_sha256':digest(ROOT / 'Engine/GpuSkinning/include/Nexora/GpuSkinning/SynchronizedSkinning.h'),
                   'test_sha256':digest(ROOT / 'Tests/GpuSkinning/SynchronizedSkinningTests.cpp')},
                'additive_pose': {'shader_artifacts':additive_shaders,'packet':additive_packet,'native':additive_native,'owned_native':additive_owned,
                   'source_sha256': {str(path):digest(ROOT / path) for path in [
                       'Engine/GpuSkinning/include/Nexora/GpuSkinning/AdditivePose.h',
                       'Engine/GpuSkinning/src/AdditivePose.cpp','Engine/GpuSkinning/src/AnimatedSkinning.cpp',
                       'Engine/GpuSkinning/include/Nexora/GpuSkinning/AnimatedSkinning.h',
                       'Engine/RHI/include/Nexora/RHI/PoseAdditiveABI.inc','Shaders/ComputePoseBlend.slang',
                       'Tests/GpuSkinning/AdditivePoseTests.cpp','CMake/Modules/NexoraPoseBlendSlang.cmake',
                       'CMake/Modules/NexoraPoseAdditiveSlang.cmake','Engine/RHI/include/Nexora/RHI/Types.h',
                       'Engine/RHI/src/ComputeReferenceArtifact.h','Engine/RHI/src/Capabilities.cpp',
                       'Engine/RHI/src/VulkanDevice.cpp','Engine/RHI/src/D3D12Device.cpp','Engine/RHI/src/MetalDevice.mm']}},
               'pose_blending': {'native':blend_native, 'shader_artifacts':blend_shaders,
                   'source_sha256':digest(ROOT / 'Shaders/ComputePoseBlend.slang'),
                   'abi_sha256':digest(ROOT / 'Engine/RHI/include/Nexora/RHI/PoseBlendABI.inc')},
               'animated_skinning': {'native':animated_native, 'shader_artifacts':palette_shaders,
                   'source_sha256':digest(ROOT / 'Shaders/ComputePosePalette.slang'),
                   'abi_sha256':digest(ROOT / 'Engine/RHI/include/Nexora/RHI/PosePaletteABI.inc')},
               'pose_sampling': {'native':pose_native, 'shader_artifacts':pose_shaders,
                   'source_sha256':digest(ROOT / 'Shaders/ComputePoseSampling.slang'),
                   'abi_sha256':digest(ROOT / 'Engine/RHI/include/Nexora/RHI/PoseSamplingABI.inc')},
               'source_sha256': digest(ROOT / 'Shaders/ComputeSkinning.slang'),
               'abi_sha256': digest(ROOT / 'Engine/RHI/include/Nexora/RHI/SkinningABI.inc')}
    (output / 'summary.json').write_text(json.dumps(summary, indent=2) + '\n')
    print(json.dumps(summary, sort_keys=True))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--source-sha', required=True)
    parser.add_argument('--link-mode', choices=['Modular', 'Monolithic'], required=True)
    parser.add_argument('--role', choices=['native', 'metal-compile'], required=True)
    run(parser.parse_args())
