#!/usr/bin/env python3
"""Test the relocated SDK from a source-free Windows consumer worker."""
import argparse
import hashlib
import re
import importlib.util
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
sys.dont_write_bytecode = True
import zlib
import zipfile


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def run(*args, cwd=None):
    print('SDK consumer', *args, flush=True)
    subprocess.run([str(a) for a in args], cwd=cwd, check=True, timeout=300)


def resolve_tool(name, explicit=None):
    path = explicit or shutil.which(name)
    if not path or not Path(path).is_file():
        raise ValueError(f'Missing SDK consumer tool: {explicit or name}')
    return Path(path).resolve()


def configure_command(cmake, source, build, sdk, zig):
    return [cmake, '-S', source, '-B', build, '-G', 'Ninja', '-DSDK:PATH='+sdk.as_posix(),
            '-DCMAKE_MAKE_PROGRAM:FILEPATH='+(sdk/'Tools/Ninja/ninja.exe').as_posix(),
            '-DZIG_EXECUTABLE:FILEPATH='+zig.as_posix()]


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--sdk', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--archive', type=Path, required=True)
    p.add_argument('--zig', type=Path)
    a = p.parse_args()
    os.environ.update(PYTHONDONTWRITEBYTECODE='1', PYTHONUTF8='1')
    cmake = resolve_tool('cmake')
    zig = resolve_tool('zig', a.zig)
    sdk, output = a.sdk.resolve(), a.output.resolve()
    check = load('sdk_check', sdk/'Tools/SDK/SDK.py')
    manifest = check.verify(sdk)
    archive_sha = hashlib.sha256(a.archive.read_bytes()).hexdigest()
    with zipfile.ZipFile(a.archive) as archive:
        if json.loads(archive.read('sdk.json')) != manifest:
            raise ValueError('consumer SDK is not the candidate ZIP manifest')
        names = [info.filename for info in archive.infolist() if not info.is_dir()]
        if len(names) != len(set(names)) or set(names) != set(manifest['files']) | {'sdk.json'}:
            raise ValueError('candidate ZIP file inventory mismatch')
        for name, digest in manifest['files'].items():
            if hashlib.sha256(archive.read(name)).hexdigest() != digest:
                raise ValueError('candidate ZIP payload differs from consumed SDK: '+name)
    output.mkdir(parents=True, exist_ok=False)
    source = output/'source 陰陽 workspace'
    source.mkdir()
    (source/'game.zig').write_text('pub const Game = struct {};\ntest "script test" {}\n', encoding='utf-8')
    (source/'project.json').write_text(json.dumps(dict(schema=1, module_name='SdkFixture', script='game.zig')), encoding='utf-8')
    (source/'CMakeLists.txt').write_text('''cmake_minimum_required(VERSION 3.25)
project(SdkConsumer LANGUAGES NONE)
find_program(ZIG_EXECUTABLE zig REQUIRED)
include("${SDK}/CMake/Modules/NexoraGameProject.cmake")
nexora_add_game_module(game_module PROJECT "${CMAKE_SOURCE_DIR}/project.json" OUTPUT "${CMAKE_BINARY_DIR}/module" ZIG "${ZIG_EXECUTABLE}")
''', encoding='utf-8')
    build = output/'build'
    run(*configure_command(cmake, source, build, sdk, zig))
    run(cmake, '--build', build, '--target', 'game_module')
    shutil.copy2(build/'module/bin/SdkFixture.dll', source/'module.dll')
    # Explicitly procedural RGBA8 test artwork; exercise canonical preparation AND native cook.
    def chunk(kind, data):
        return struct.pack('>I', len(data))+kind+data+struct.pack('>I', zlib.crc32(kind+data))
    (source/'sheet.png').write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>IIBBBBB', 2,2,8,6,0,0,0))+chunk(b'IDAT', zlib.compress((b'\0'+b'\xff\0\xff\xff'*2)*2))+chunk(b'IEND',b''))
    (source/'atlas.json').write_text(json.dumps(dict(type='atlas', id=[501,502], width=16, images=[dict(path='sheet.png', grid=[1,1])])), encoding='utf-8')
    (source/'clip.json').write_text(json.dumps(dict(type='clip', id=[503,504], atlas=[501,502], frames=[dict(region=1, seconds=0.1)])), encoding='utf-8')
    for kind in ('atlas','clip'):
        run(sys.executable, sdk/'Tools/TwoD/PrepareAssets.py', source/(kind+'.json'), '--compiler', sdk/'bin/NexoraTwoDAssetCompiler.exe', '--output', source/('asset.nx2'+kind))
    (source/'game.json').write_text(json.dumps(dict(schema=1, id='com.nexora.sdk-fixture', title='SDK TEST FIXTURE', scene='Main', module='module.dll', audio='off',
        display=dict(width=1920, height=1080, mode='windowed', resizable=True),
        assets=[dict(kind=k, path='asset.nx2'+k) for k in ('atlas','clip')])), encoding='utf-8')
    package = output/'relocated game 陰陽'
    run(sys.executable, sdk/'Tools/TwoD/ExportGame.py', source/'game.json',
        '--runtime', sdk/'bin/NexoraGameHost.exe', '--output', package,
        '--compiler', sdk/'bin/NexoraTwoDAssetCompiler.exe', '--vc-redist', sdk/'bin',
        '--executable-name', 'SdkFixture.exe')
    for i in range(2):
        report = output/f'report-{i}.json'
        run(package/'SdkFixture.exe', '--frames', '600', '--report', report, '--save-directory', output/'saves', cwd=output)
        observed = json.loads(report.read_text(encoding='utf-8'))
        if observed['status'] != 'PASS' or not observed['allocations_balanced'] or not observed['project_mode']:
            raise ValueError('headless host regression')
    # Build the real reusable Zig diagnostic from the exact SDK bytes, not producer sources.
    (source/'game.zig').write_text("""const nx = @import("nexora");
pub const Game = struct {
    diagnostic: nx.hd2d_diagnostic.State = .{},
    pub fn start(self: *Game, ctx: *const nx.game.Context) !void {
        try ctx.activateScene("Main");
        try self.diagnostic.start(&ctx.host, .{ .automated = true });
    }
    pub fn update(self: *Game, _: *const nx.game.Context, delta: f64) !void {
        try self.diagnostic.update(delta);
    }
    pub fn stop(self: *Game, ctx: *const nx.game.Context) void {
        self.diagnostic.stop() catch |err| ctx.log("HD2D STOP FAIL {s}", .{@errorName(err)});
    }
};
test "diagnostic defaults are interactive" {
    const std = @import("std");
    try std.testing.expect(!(nx.hd2d_diagnostic.Options{}).automated);
}
""", encoding='utf-8')
    run(cmake, '--build', build, '--target', 'game_module')
    shutil.copy2(build/'module/bin/SdkFixture.dll', source/'module.dll')
    # The first package deliberately owns eager Atlas/Clip resources. Keep that fixture
    # intact; the separate HD2D package must start empty to assert its owned assets retire.
    diagnostic_project = json.loads((source/'game.json').read_text(encoding='utf-8'))
    diagnostic_project['assets'] = []
    (source/'game.json').write_text(json.dumps(diagnostic_project), encoding='utf-8')
    hd2d = output/'HD2D relocated 陰陽'
    run(sys.executable, sdk/'Tools/TwoD/ExportGame.py', source/'game.json',
        '--runtime', sdk/'bin/NexoraGameHost.exe', '--output', hd2d,
        '--compiler', sdk/'bin/NexoraTwoDAssetCompiler.exe', '--vc-redist', sdk/'bin',
        '--executable-name', 'SdkFixture.exe')
    inventory_path = hd2d/'inventory.json'
    inventory = json.loads(inventory_path.read_text(encoding='utf-8'))
    for name in ('Noto-CJK-OFL.txt', 'Noto-CJK-NOTICE.md'):
        target = hd2d/'licenses'/name
        target.parent.mkdir(exist_ok=True)
        shutil.copy2(sdk/'licenses'/name, target)
        inventory['files'][target.relative_to(hd2d).as_posix()] = hashlib.sha256(target.read_bytes()).hexdigest()
    inventory_path.write_text(json.dumps(inventory, indent=2)+'\n', encoding='utf-8')
    for name, digest in inventory['files'].items():
        if hashlib.sha256((hd2d/name).read_bytes()).hexdigest() != digest:
            raise ValueError('HD2D inventory mismatch')
    gamepad_notifications = False
    for native in (False, True):
        label = 'native' if native else 'fallback'
        report = output/f'hd2d-{label}.json'
        command = [str(hd2d/'SdkFixture.exe'), '--frames', '144', '--report', str(report),
                   '--save-directory', str(output/'hd2d-saves')]
        if native: command += ['--native', '--backend', 'dx12', '--gpu-timing']
        result = subprocess.run(command, cwd=output, capture_output=True, timeout=180)
        (output/f'hd2d-{label}.stdout.log').write_bytes(result.stdout)
        (output/f'hd2d-{label}.stderr.log').write_bytes(result.stderr)
        logs = (result.stdout+result.stderr).decode('utf-8', 'replace')
        if result.returncode:
            raise ValueError(f'HD2D {label} exited {result.returncode} in {output}: {logs[-3000:]}')
        observed = json.loads(report.read_text(encoding='utf-8'))
        print('HD2D consumer '+label+' '+json.dumps({key: observed[key] for key in
            ('status','allocations_balanced','asset_active_bytes','asset_staging_bytes',
             'ui_frames','native_frames','effects_completed_frame','effects_timing_mask')}), flush=True)
        for line in logs.splitlines():
            if 'HD2D STOP' in line: print(line, flush=True)
        if (observed['status'] != 'PASS' or not observed['allocations_balanced'] or
            observed['asset_active_bytes'] or observed['asset_staging_bytes'] or
            'HD2D STOP PASS phase_mask=4095 reloads=2' not in logs or 'FAIL' in logs):
            raise ValueError('HD2D lifecycle/fallback regression: '+label+'; diagnostic logs: '+logs[-3000:])
        if native:
            gamepad_notifications = 'native_gamepad discovery=device_notifications' in logs
            if tuple(map(int, manifest['version'].split('.'))) >= (0, 3, 1) and not gamepad_notifications:
                raise ValueError('SDK did not enable device-notification gamepad discovery')
            if observed['native_frames'] != 144 or 'features=7' not in logs:
                raise ValueError('SDK did not execute native HD2D effects')
            if any(observed[k] for k in ('effects_scene_bytes','effects_shadow_bytes',
                                         'effects_bloom_bytes','effects_upload_capacity_bytes')):
                raise ValueError('effects-off resources retained')
        elif 'features=0' not in logs:
            raise ValueError('headless claimed native effects')
    # Exercise the actual authored catalog through the packaged generic Shipping host.
    (source/'game.zig').write_text('const nx = @import("nexora");\npub const Game = struct {\n    state: nx.scene_diagnostic.State = .{},\n    pub fn start(self: *Game, ctx: *const nx.game.Context) !void { try self.state.start(ctx); }\n    pub fn update(self: *Game, ctx: *const nx.game.Context, _: f64) !void { try self.state.update(ctx); }\n    pub fn stop(self: *Game, ctx: *const nx.game.Context) void { self.state.stop(ctx); }\n};\n', encoding='utf-8')
    run(cmake, '--build', build, '--target', 'game_module')
    shutil.copy2(build/'module/bin/SdkFixture.dll', source/'module.dll')
    (source/'empty.txt').write_text('scene', encoding='utf-8')
    for name in ('Start', 'Main'):
        run(sdk/'bin/NexoraTwoDAssetCompiler.exe', 'scene-empty', source/'empty.txt', source/(name+'.scene'))
    run(sdk/'bin/NexoraTwoDAssetCompiler.exe', 'scene-sprite', source/'asset.nx2atlas', source/'Title.scene')
    scene_project = dict(schema=1, id='com.nexora.scenes', title='Authored scenes',
        scene='Start.scene', module='module.dll', audio='off', assets=[],
        scenes=[dict(id=[501, i], path=name+'.scene') for i, name in enumerate(('Start','Title','Main'), 1)])
    (source/'game.json').write_text(json.dumps(scene_project), encoding='utf-8')
    scene_package = output/'Scene relocated 陰陽'
    run(sys.executable, sdk/'Tools/TwoD/ExportGame.py', source/'game.json',
        '--runtime', sdk/'bin/NexoraGameHost.exe', '--output', scene_package,
        '--compiler', sdk/'bin/NexoraTwoDAssetCompiler.exe', '--vc-redist', sdk/'bin',
        '--executable-name', 'SdkFixture.exe')
    for native in (False, True):
        label = 'native' if native else 'headless'
        report = output/f'scene-{label}.json'
        command = [str(scene_package/'SdkFixture.exe'), '--frames', '60', '--report', str(report),
                   '--save-directory', str(output/'scene-saves')]
        if native: command += ['--native', '--backend', 'dx12']
        result = subprocess.run(command, cwd=output, capture_output=True, timeout=180)
        (output/f'scene-{label}.stdout.log').write_bytes(result.stdout)
        (output/f'scene-{label}.stderr.log').write_bytes(result.stderr)
        logs = (result.stdout + result.stderr).decode('utf-8', 'replace')
        if result.returncode or 'SCENE DIAGNOSTIC PASS' not in logs or 'SCENE DIAGNOSTIC FAIL' in logs:
            raise ValueError('packaged scene consumer failed: '+label+' '+logs[-3000:])
        observed = json.loads(report.read_text(encoding='utf-8'))
        if observed['status'] != 'PASS' or not observed['allocations_balanced']:
            raise ValueError('scene host lifecycle regression')
        if native and observed['native_frames'] != 60:
            raise ValueError('scene native presentation did not run')
    # Rebuild through the same source-free SDK with an unreachable proxy. No SDK mutation,
    # source fallback, producer cache or compiler download is allowed in this consumer job.
    proxy_keys = ('HTTP_PROXY', 'HTTPS_PROXY', 'http_proxy', 'https_proxy')
    previous = {key: os.environ.get(key) for key in proxy_keys}
    try:
        for key in proxy_keys: os.environ[key] = 'http://127.0.0.1:9'
        with (source/'game.zig').open('a', encoding='utf-8') as script:
            script.write('\n// Offline independent SDK rebuild.\n')
        run(cmake, '--build', build, '--target', 'game_module')
    finally:
        for key, value in previous.items():
            if value is None: os.environ.pop(key, None)
            else: os.environ[key] = value
    if check.verify(sdk) != manifest:
        raise ValueError('consumer modified the SDK')
    (output/'acceptance.json').write_text(json.dumps(dict(status='PASS', version=manifest['version'], source_commit=manifest['source_commit'],
        archive_sha256=archive_sha, two_processes=True, canonical_atlas_clip=True, real_zig_hd2d=True, hd2d_reload_cycles=2, offline_rebuild=True,
        authored_scene_headless=True, authored_scene_dx12=True,
        gamepad_device_notifications=gamepad_notifications,
        physical_windows='NOT_RUN', native_dx12='PASS'), indent=2)+'\n', encoding='utf-8')



if __name__ == '__main__':
    main()
