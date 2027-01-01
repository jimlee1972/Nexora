"""Build a local Windows SDK only when explicitly launched by the user."""
import hashlib
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile
from datetime import datetime
from NextVersion import next_version
from CheckMSVC import scan

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / 'build/windows-sdk'
NINJA_SHA = '07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65'
SDK_FLAGS = [
    '-DCMAKE_BUILD_TYPE=Shipping', '-DNEXORA_LINK_MODE=Monolithic',
    '-DNEXORA_SHIPPING_PROFILE=Full', '-DBUILD_TESTING=OFF',
    '-DNEXORA_ENABLE_NATIVE_BACKENDS=ON', '-DNEXORA_ENABLE_VULKAN_BACKEND=OFF',
    '-DNEXORA_ENABLE_2D=ON', '-DNEXORA_ENABLE_ZIG_GAMEPLAY=OFF',
    '-DNEXORA_ENABLE_EDITOR=OFF', '-DNEXORA_ENABLE_EDITOR_SDK=OFF',
    '-DNEXORA_ENABLE_EDITOR_GRAPHICAL_SHELL=OFF', '-DNEXORA_BUILD_SHOWCASE=OFF',
    '-DNEXORA_BUILD_PROJECT_PLAYER=OFF', '-DNEXORA_ENABLE_SLANG=OFF',
    '-DNEXORA_2D_GAME_TARGET=NexoraGameHost', '-DNEXORA_2D_GAME_PROJECT=game.nx2game',
]


def windows_environment():
    # os.environ is case-insensitive on Windows, but a plain dict copy is not.
    env = {key.upper(): value for key, value in os.environ.items()}
    root = env.get('SYSTEMROOT') or env.get('WINDIR')
    if not root:
        raise ValueError('找不到 Windows 系統目錄，請檢查 SystemRoot 和 WINDIR 環境變數。')
    env['SYSTEMROOT'] = root
    return env


def msvc_environment():
    """Use the developer prompt only for the SDK producer process tree."""
    base = windows_environment()
    if (base.get('VSCMD_ARG_TGT_ARCH') == 'x64' and base.get('VCTOOLSREDISTDIR')
            and shutil.which('cl.exe')):
        return base
    where = Path(base.get('PROGRAMFILES(X86)', '')) / 'Microsoft Visual Studio/Installer/vswhere.exe'
    message = ('Install Visual Studio 2022 Build Tools with Desktop development with C++, '
               'MSVC x64/x86 and the Windows 10 or 11 SDK, or run in an x64 developer prompt.')
    if not where.is_file():
        raise ValueError(message)
    installation = subprocess.check_output(
        [where, '-latest', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
         '-property', 'installationPath', '-utf8'], encoding='utf-8-sig').strip()
    setup = Path(installation) / 'VC/Auxiliary/Build/vcvars64.bat'
    if not installation or not setup.is_file():
        raise ValueError(message)
    # Keep the path out of shell syntax, including spaces and parentheses in Program Files.
    output = subprocess.check_output(
        'cmd.exe /d /u /v:off /c call "%NEXORA_VC_INIT%" >nul && set',
        executable=str(Path(base['SYSTEMROOT']) / 'System32/cmd.exe'),
        env={**base, 'NEXORA_VC_INIT': str(setup)}, encoding='utf-16-le')
    env = {line.partition('=')[0].upper(): line.partition('=')[2]
           for line in output.splitlines() if '=' in line and not line.startswith('=')}
    if not env.get('VCTOOLSREDISTDIR') or not env.get('WINDOWSSDKDIR'):
        raise ValueError(message)
    return env


def ninja_tools(folder):
    """Use the same reviewed Ninja archive as the locked SDK producer."""
    url = 'https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip'
    archive = folder / 'ninja-win.zip'
    with urllib.request.urlopen(url, timeout=90) as source, archive.open('xb') as out:
        shutil.copyfileobj(source, out)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != NINJA_SHA:
        raise ValueError('Ninja 1.13.2 ZIP checksum mismatch')
    ninja = folder / 'ninja.exe'
    with zipfile.ZipFile(archive) as payload:
        ninja.write_bytes(payload.read('ninja.exe'))
    license_file = folder / 'COPYING'
    with urllib.request.urlopen('https://raw.githubusercontent.com/ninja-build/ninja/v1.13.2/COPYING',
                                timeout=60) as response:
        license_file.write_bytes(response.read())
    return ninja, license_file


def run(command, env, log):
    diagnostics = {}
    with subprocess.Popen(command, cwd=ROOT, env=env, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT) as proc:
        for line in proc.stdout:
            try:
                text = line.decode('utf-8')
            except UnicodeDecodeError:
                text = line.decode('mbcs', errors='replace')
            print(text, end='', flush=True)
            log.write(text)
            if re.search(r'\b(?:C|LNK|D)\d{4}\s*:', text):
                diagnostics.setdefault(text.rstrip(), None)
        if proc.wait():
            if diagnostics:
                summary = '\n'.join(['MSVC diagnostics (unique):', *diagnostics])
                print(summary, flush=True)
                print(summary, file=log)
            raise subprocess.CalledProcessError(proc.returncode, command)


def build(log, *, version=None):
    if os.name != 'nt' or sys.version_info < (3, 10) or sys.maxsize <= 2**32:
        raise ValueError('Requires Windows x64 and 64-bit Python 3.10+')
    count, candidates = scan()
    for line in [f'MSVC source scan: {count} files, {len(candidates)} candidates', *candidates]:
        print(line, flush=True)
        print(line, file=log)
    env = msvc_environment()
    cmake = shutil.which('cmake.exe', path=env.get('PATH'))
    if not cmake:
        raise ValueError('Install CMake 3.25+ and add it to PATH')
    crt = [p for p in (Path(env['VCTOOLSREDISTDIR']) / 'x64').glob('Microsoft.VC*.CRT') if p.is_dir()]
    if len(crt) != 1:
        raise ValueError('Expected one x64 MSVC CRT directory')
    source = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip()
    if version is None:
        tags = subprocess.check_output(['git', 'ls-remote', '--tags', '--refs',
                                        'https://github.com/jimlee1972/Nexora.git',
                                        'refs/tags/sdk-2d-windows-x64-v*'], text=True, timeout=120)
        version = next_version(line.split('refs/tags/')[-1] for line in tags.splitlines())
    print(f'Windows x64 DX12 SDK {version} (local preview) | {source} | Editor OFF', flush=True)
    obj = BUILD / 'out'
    tools = BUILD / 'tools'
    tools.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=BUILD) as temp:
        ninja, license_file = ninja_tools(Path(temp))
        for file in (ninja, license_file):
            target = tools / file.name
            if not target.exists() or target.read_bytes() != file.read_bytes():
                file.replace(target)
    ninja = tools / 'ninja.exe'
    run([cmake, '--preset', 'windows-development', '-B', obj,
         '-DCMAKE_MAKE_PROGRAM:FILEPATH=' + ninja.as_posix(), *SDK_FLAGS], env, log)
    run([cmake, '--build', obj, '--target', 'NexoraGameHost', 'NexoraTwoDAssetCompiler',
         '--parallel', '3', '--', '-k', '0'], env, log)
    delivery = BUILD / 'packages' / datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    run([sys.executable, '-B', '-X', 'utf8', 'Tools/SDK/SDK.py', 'package',
         '--build', obj, '--output', delivery, '--redist', crt[0], '--ninja', ninja,
         '--ninja-license', tools / 'COPYING', '--version', version, '--commit', source], env, log)
    archive = delivery / f'Nexora-2D-SDK-Windows-x64-{version}.zip'
    with archive.open('rb') as stream:
        digest = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(block)
    if archive.with_suffix('.zip.sha256').read_text(encoding='ascii').split()[0] != digest.hexdigest():
        raise ValueError('SDK ZIP checksum mismatch')
    print('本機 SDK 建置完成，未發布。')
    for title, path in [('輸出資料夾', delivery), ('SDK ZIP', archive),
                        ('GameHost', delivery / 'sdk/bin/NexoraGameHost.exe')]:
        print(title, '=', path)
        print(title, '=', path, file=log)
    return delivery


if __name__ == '__main__':
    BUILD.mkdir(parents=True, exist_ok=True)
    with (BUILD / 'build.log').open('w', encoding='utf-8', buffering=1) as log:
        try:
            build(log)
        except (ValueError, OSError, KeyError, subprocess.SubprocessError, zipfile.BadZipFile) as error:
            print(error, file=log)
            sys.exit(str(error))
