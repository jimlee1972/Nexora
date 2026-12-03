"""Inspect original SDK/reimport/service JSON observations; never run native code."""
import hashlib
from pathlib import PurePosixPath
import re
import zipfile

from AuditEditorEvidence import require
from AuditEditorPackageEvidence import json_object, members, read_small, stream_digest

MAX_CAPTURE = 64 * 1024**2
MAX_CAPTURES = 128
COMMON = ('passed', 'scope', 'readonly', 'phases', 'pool_handle', 'source_hashes',
          'sdk_compiled_from_saved_settings', 'authoring_unchanged')
SDK = ('actual_native_replacements', 'state_codec_payload_bytes', 'obsolete_result_discarded',
       'stop_cancelled_compilation', 'reloads', 'rejected_reloads', 'retired_library_finalizers')
REIMPORT = ('reimport_publications', 'corrupt_and_missing_retained', 'half_frame_clock_preserved',
            'reimported_sdk_build_verified', 'saved_reopen_verified', 'reimports')


def digest(value):
    return isinstance(value, str) and re.fullmatch('[0-9a-f]{64}', value)


def verify_common(value, readonly):
    require(value.get('scope') == 'configured Editor SDK source/animation/pool adoption' and
            value.get('readonly') is readonly and 'failure' not in value,
            'unexpected or failed original source workflow')
    require(all(value.get(k) is True for k in
                ('passed', 'sdk_compiled_from_saved_settings', 'authoring_unchanged')),
            'incomplete original source workflow')
    require(isinstance(value.get('pool_handle'), str) and
            re.fullmatch('[0-9]+:[0-9]+:[0-9]+', value['pool_handle']), 'missing original pool identity')
    hashes = value.get('source_hashes')
    require(isinstance(hashes, dict) and hashes and
            all(isinstance(k, str) and k and digest(v) for k,v in hashes.items()),
            'missing original authored-source hashes')
    phases = value.get('phases', [])
    require(isinstance(phases, list) and len(phases) == 5 and
            all(isinstance(e, dict) and type(e.get('phase')) is int for e in phases) and
            [e['phase'] for e in phases] == list(range(5)), 'incomplete original five-phase observations')
    for phase,e in enumerate(phases):
        require(type(e.get('commits')) is int and e['commits'] == (1,1,2,3,4)[phase] and
                type(e.get('visible')) is int and e['visible'] == (5 if phase == 2 else 3),
                'invalid original scene commit/visible-source observation')
        require(digest(e.get('mask_sha256')) and type(e.get('independent_3d_pixels')) is int and
                e['independent_3d_pixels'] == 36, 'missing original independent pixel observations')
        viewport, colors = e.get('viewport'), e.get('colors')
        require(isinstance(viewport, list) and len(viewport) == 4 and
                all(type(n) is int and n >= 0 for n in viewport) and min(viewport[2:]) > 0 and
                isinstance(colors, list) and len(colors) == 4 and
                all(type(n) is int and n >= 0 for n in colors) and
                sum(colors) <= viewport[2]*viewport[3], 'invalid original pixel inventory')


def verify_sdk(value):
    verify_common(value, True)
    require(type(value.get('actual_native_replacements')) is int and
            value['actual_native_replacements'] == 33 and
            type(value.get('state_codec_payload_bytes')) is int and value['state_codec_payload_bytes'] == 80,
            'incomplete original SDK replacement/codec observations')
    require(value.get('obsolete_result_discarded') is True and
            value.get('stop_cancelled_compilation') is True, 'missing original obsolete/Stop observations')
    live = value.get('reloads', [])
    require(isinstance(live, list) and len(live) == 34 and
            all(isinstance(e, dict) and type(e.get('code')) is int for e in live) and
            [e['code'] for e in live] == list(range(34)), 'incomplete original SDK dispatch sequence')
    for i,e in enumerate(live):
        require(type(e.get('accepted')) is int and e['accepted'] == i and
                type(e.get('runtime_generation')) is int and e['runtime_generation'] == i+1 and
                type(e.get('ticks')) is int and e['ticks'] > 0,
                'invalid original SDK generation/counter')
        require(all(isinstance(e.get(k), str) and re.fullmatch(pattern, e[k]) for k,pattern in
                    (('scene','[0-9]+'),('ids','[0-9]+,[0-9]+'),('pool','[0-9]+:[0-9]+:[0-9]+')))
                and e['pool'] == value['pool_handle'], 'invalid original SDK handles')
    require(len({(e['scene'], e['ids'], e['pool']) for e in live}) == 1 and
            all(b['ticks'] > a['ticks'] for a,b in zip(live,live[1:])), 'original SDK state/handles reset')
    expected = [dict(code=code, fault=fault, compile=invalid) for code,fault,invalid in
                ((101,0,True),(102,1,False),(103,2,False),(104,3,False),(106,6,False),(107,7,False))]
    rejected = value.get('rejected_reloads')
    require(isinstance(rejected, list) and len(rejected) == 7 and rejected[:6] == expected and
            all(type(e.get('compile')) is bool and type(e.get('code')) is int and
                type(e.get('fault')) is int for e in rejected[:6]) and
            rejected[-1] == dict(code=34, fault='old Capture write'), 'incomplete original seven rejects')
    finalizers = value.get('retired_library_finalizers', [])
    require(isinstance(finalizers, list) and all(isinstance(e, list) and len(e) == 4 and
            all(isinstance(v, str) and re.fullmatch('-?[0-9]+',v) for v in e) for e in finalizers) and
            set(map(str,range(33))) <= {e[0] for e in finalizers}, 'missing original SDK finalizers')


def verify_reimport(value):
    verify_common(value, False)
    require(type(value.get('reimport_publications')) is int and value['reimport_publications'] == 70 and
            all(value.get(k) is True for k in ('corrupt_and_missing_retained',
                'half_frame_clock_preserved','reimported_sdk_build_verified','saved_reopen_verified')),
            'incomplete original reimport70/Build/reopen observations')
    rows = value.get('reimports', [])
    require(isinstance(rows, list) and len(rows) == 32 and all(isinstance(e, dict) for e in rows),
            'incomplete original reimport cycle inventory')
    for i,e in enumerate(rows,1):
        require(type(e.get('cycle')) is int and e['cycle'] == i and
                type(e.get('publications')) is int and e['publications'] == 2*i and
                type(e.get('pivot')) is int and e['pivot'] == 2+i%2 and
                type(e.get('alternate')) is bool and e['alternate'] == bool(i%2) and
                digest(e.get('mask_sha256')) and type(e.get('independent_3d_pixels')) is int and
                e['independent_3d_pixels'] == 36, 'invalid original reimport cycle observation')


def inspect_source_workflows(path):
    observations, hashes, captures = {}, {}, {}
    with zipfile.ZipFile(path) as archive:
        files = members(archive)
        for role in ('services','reload','reimport'):
            prefix = 'artifacts/editor-packaged-source-' + role + '/'
            names = [n for n in files if re.fullmatch(re.escape(prefix) +
                     r'source-services-[0-9]+/receipt\.json', n)]
            require(len(names) == 1, 'one original timestamped ' + role + ' receipt required')
            name = names[0]
            data = read_small(archive,files,name)
            value = json_object(data)
            if role == 'reload':
                verify_sdk(value)
            elif role == 'reimport':
                verify_reimport(value)
            else:
                verify_common(value,True)
            allowed = COMMON + (SDK if role == 'reload' else REIMPORT if role == 'reimport' else ())
            observations[role] = {k:value[k] for k in allowed}
            hashes[name] = hashlib.sha256(data).hexdigest()
            inventory = value.get('captures', [])
            require(isinstance(inventory,list) and 0 < len(inventory) <= MAX_CAPTURES,
                    'bounded original source-workflow capture inventory required')
            observed = {}
            for item in inventory:
                require(isinstance(item,dict), 'invalid original capture entry')
                filename, expected = item.get('file'), item.get('sha256')
                require(isinstance(filename,str) and re.fullmatch(r'[A-Za-z0-9_.-]+\.png',filename)
                        and filename not in observed and digest(expected), 'unsafe or duplicate original capture')
                target = str(PurePosixPath(name).parent / filename)
                require(target in files and files[target].file_size <= MAX_CAPTURE,
                        'missing or oversized original source-workflow capture')
                with archive.open(files[target]) as stream:
                    actual, count = stream_digest(stream,MAX_CAPTURE)
                require(actual == expected and count == files[target].file_size,
                        'original source-workflow capture hash mismatch')
                observed[filename] = actual
            require({f'phase-{n}.png' for n in range(5)} <= observed.keys(),
                    'missing original five-phase capture bytes')
            captures[role] = observed
    return dict(source_workflow_observations=observations, source_workflow_receipt_sha256=hashes,
                source_workflow_capture_sha256=captures)
