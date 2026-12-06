"""Manual-only monolithic CPU allocation failure acceptance; never a local preflight."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

from RunGpuSkinningAcceptance import ROOT, clean_source, cpu_compiler_identity, digest, require


def run(args):
    clean_source(args.source_sha)
    require(sys.platform == {'linux':'linux','windows':'win32','macos':'darwin'}[args.platform],
            'actual fault host differs from requested platform')
    path = ROOT / 'Tools/Hardening/CpuAnimationFaultAcceptance.json'
    recipe = json.loads(path.read_text())
    profile = recipe['profiles']['faults']
    build = args.build.resolve(strict=True)
    cache = {}
    for line in (build / 'CMakeCache.txt').read_text().splitlines():
        if line.startswith(('#','//')) or '=' not in line or ':' not in line.split('=',1)[0]:
            continue
        key, value = line.split('=',1)
        cache[key.split(':',1)[0]] = value
    require(Path(cache['CMAKE_HOME_DIRECTORY']).resolve() == ROOT, 'foreign fault source tree')
    require(cache['CMAKE_BUILD_TYPE'] == 'Development', 'wrong fault configuration')
    for key, value in profile['cache'].items():
        require(cache.get(key) == value, 'missing required fault feature: ' + key)
    output = build / 'cpu-fault-acceptance'
    output.mkdir(exist_ok=True)
    # Reuse the actual C++ identity probe without executing its GPU acceptance entry point.
    (build / 'skinning-acceptance').mkdir(exist_ok=True)
    compiler = cpu_compiler_identity(build, cache)
    shutil.copyfile(build / 'skinning-acceptance/cpu-compiler.cmake', output / 'cpu-compiler.cmake')
    registry = json.loads(subprocess.check_output(['ctest','--test-dir',str(build),'--show-only=json-v1'],text=True))
    (output / 'registry.json').write_text(json.dumps(registry,indent=2)+'\n')
    registered = [test['name'] for test in registry['tests']]
    required = profile['tests']
    require(len(required) == 10 and all(registered.count(name) == 1 for name in required),
            'missing/duplicate required monolithic fault case')
    require(registered.count('runtime.v1_m5_feature_strip') == 1 and
            'runtime.v1_m5_asset_pipeline' not in registered, 'asset implementation must be stripped')
    report = output / 'tests.xml'
    expression = '^('+'|'.join(re.escape(name) for name in required)+')$'
    subprocess.run(['ctest','--test-dir',str(build),'--output-on-failure','--no-tests=error',
        '--parallel','2','-R',expression,'--output-junit',str(report)],check=True,timeout=1200)
    tree = ET.parse(report).getroot()
    cases = list(tree.iter('testcase'))
    require(len(cases) == len(required) and {c.get('name') for c in cases} == set(required),
            'fault JUnit exact case mismatch')
    require(not any(list(tree.iter(tag)) for tag in ['skipped','failure','error']),
            'required allocation fault test skipped or failed')
    proofs, binaries = {}, {}
    for name, specification in recipe['proofs'].items():
        case = next(c for c in cases if c.get('name') == name)
        lines = [line for line in (case.findtext('system-out') or '').splitlines()
                 if line.startswith(specification['prefix']+' ')]
        require(len(lines) == 1, 'missing actual fault proof: '+name)
        actual = {k:int(v) for k,v in (field.split('=',1) for field in lines[0].split()[1:])}
        require(actual == specification['expected'], 'incomplete fault rollback/retry proof: '+name)
        proofs[name] = actual
        command = next(test['command'] for test in registry['tests'] if test['name'] == name)
        binary = Path(command[0]).resolve(strict=True)
        require(binary.is_relative_to(build) and command[1:] == ['limits'], 'foreign fault producer')
        binaries[name] = dict(name=binary.name,sha256=digest(binary))
    shutil.copyfile(build / 'Testing/Temporary/LastTest.log', output / 'LastTest.log')
    summary = dict(schema_version=1,source_sha=args.source_sha,recipe_sha256=digest(path),
        profile='faults',platform=args.platform,host=sys.platform,link_mode='Monolithic',
        status='passed_selected_current_source_profile',tests=required,proofs=proofs,binaries=binaries,
        cache={key:cache[key] for key in profile['cache']},compiler=compiler,
        monolithic_allocation_faults_accepted=True,modular_allocation_faults_accepted=False,
        native_gpu_executed=False,physical_accepted=False,production_accepted=False,full_m8_accepted=False,
        source_sha256={name:digest(ROOT / name) for name in recipe['source_files']})
    (output / 'summary.json').write_text(json.dumps(summary,indent=2)+'\n')
    print(json.dumps(summary,sort_keys=True))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--build',type=Path,required=True)
    parser.add_argument('--source-sha',required=True)
    parser.add_argument('--platform',choices=['linux','windows','macos'],required=True)
    run(parser.parse_args())
