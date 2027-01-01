"""User-launched Windows SDK validation and publication. Never dispatch Actions."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
import zipfile

import BuildLocal
import NextVersion
import VerifyPromotion
from UpdateMain import REPO, command, fetch_main, source_commit, update_main

ROOT = BuildLocal.ROOT
BUILD = BuildLocal.BUILD
ZIG = '0.17.1'
ZIG_SHA = 'b03f477a1943673e02aca0f570e8030dffd536ce1f45cbc4d3326ec31159562e'


def preflight(source, tag):
    if source_commit() != source:
        raise ValueError('驗證期間本機 HEAD 已變更，請重新執行。')
    base = fetch_main()
    if subprocess.run(['git', 'merge-base', '--is-ancestor', base, source], cwd=ROOT).returncode:
        raise ValueError('驗證期間 GitHub main 已更新，請重新執行 PublishNexoraSDK.cmd。')
    ref = 'refs/tags/' + tag
    existing = command('git', 'ls-remote', '--refs', 'origin', ref)
    if existing and existing != source + '\t' + ref:
        raise ValueError('版本標籤已指向其他提交，停止發布。')
    if command('gh', 'api', '--paginate', f'repos/{REPO}/releases?per_page=100',
               '--jq', f'.[] | select(.tag_name == "{tag}") | .html_url'):
        raise ValueError('GitHub 已有同版本的發布或草稿，請先確認。')


def zig_executable():
    found = shutil.which('zig.exe')
    if found and command(found, 'version') == ZIG:
        return Path(found).resolve()
    folder = BUILD / 'tools' / ('zig-' + ZIG)
    exe = folder / 'zig.exe'
    if not exe.exists():
        folder.parent.mkdir(parents=True, exist_ok=True)
        name = 'zig-x86_64-windows-' + ZIG
        with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
            path = Path(tmp) / 'zig.zip'
            url = f'https://ziglang.org/download/{ZIG}/{name}.zip'
            print('下載 Zig', ZIG, url)
            with urllib.request.urlopen(url, timeout=120) as data, path.open('xb') as out:
                shutil.copyfileobj(data, out)
            if hashlib.sha256(path.read_bytes()).hexdigest() != ZIG_SHA:
                raise ValueError('Zig SHA-256 不符。')
            with zipfile.ZipFile(path) as archive:
                archive.extractall(tmp)
            (Path(tmp) / name).rename(folder)
    if command(exe, 'version') != ZIG:
        raise ValueError('需要 Zig ' + ZIG)
    return exe


def consumer_env(zig, temp):
    # Never move installed toolchains or change system ACLs on a developer machine.
    env = BuildLocal.windows_environment()
    for key in ('INCLUDE', 'LIB', 'LIBPATH', 'VCINSTALLDIR', 'VCTOOLSINSTALLDIR',
                'WINDOWSSDKDIR', 'VSINSTALLDIR', 'GH_TOKEN', 'GITHUB_TOKEN', 'ZIG_LIB_DIR'):
        env.pop(key, None)
    # Do not load an unrelated toolchain file, Python startup path or generator.
    for key in list(env):
        if key.startswith(('CMAKE_', 'NEXORA_')) or key in ('PYTHONHOME', 'PYTHONPATH', 'CC', 'CXX'):
            del env[key]
    windows = Path(env['SYSTEMROOT'])
    cmake = shutil.which('cmake.exe')
    if not cmake:
        raise ValueError('找不到使用端 CMake，請確認 PATH。')
    env['PATH'] = os.pathsep.join(map(str, [zig.parent, Path(cmake).parent,
                                           Path(sys.executable).parent, windows / 'System32', windows]))
    env['PYTHONUTF8'] = '1'
    env['PYTHONDONTWRITEBYTECODE'] = '1'
    env['PYTHONNOUSERSITE'] = '1'
    env['TEMP'] = env['TMP'] = env['TMPDIR'] = str(temp)
    env['ZIG_GLOBAL_CACHE_DIR'] = str(temp / 'global')
    env['ZIG_LOCAL_CACHE_DIR'] = str(temp / 'local')
    return env


def validate(delivery, version, source, tag, zig, log):
    archive = delivery / f'Nexora-2D-SDK-Windows-x64-{version}.zip'
    evidence = delivery / 'evidence'
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        temp = Path(tmp)
        sdk = temp / 'SDK 陰陽'
        checksum = archive.with_suffix('.zip.sha256')
        expected = checksum.read_text(encoding='ascii').strip()
        if expected != file_digest(archive) + '  ' + archive.name:
            raise ValueError('解壓前 SDK ZIP 校驗失敗。')
        with zipfile.ZipFile(archive) as zipped:
            zipped.extractall(sdk)
        BuildLocal.run([sys.executable, '-B', '-X', 'utf8', ROOT / 'Tools/SDK/VerifyConsumer.py',
                        '--sdk', sdk, '--archive', archive, '--output', evidence, '--zig', zig],
                       consumer_env(zig, temp), log)
    receipt = VerifyPromotion.verify(delivery, evidence, source, tag)
    if checksum.read_text(encoding='ascii').strip() != receipt['archive_sha256'] + '  ' + archive.name:
        raise ValueError('SDK ZIP 校驗檔內容不符。')
    if (receipt.get('two_processes') is not True or receipt.get('canonical_atlas_clip') is not True
            or receipt.get('hd2d_reload_cycles') != 2):
        raise ValueError('使用端缺少雙程序、圖集動畫或 HD2D 重載驗證。')
    record = delivery / 'validation.txt'
    record.write_text(f'Windows local SDK consumer PASS\nSource: {source}\nTag: {tag}\n'
                      'No full Actions matrix or hosted toolchain isolation was run.\n'
                      + json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
    assets = {path: file_digest(path) for path in (checksum, delivery / 'sdk.json', record)}
    assets[archive] = receipt['archive_sha256']
    return assets


def file_digest(path):
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def check_assets(release, expected):
    assets = release['assets']
    uploaded = {a['name']: a.get('digest') for a in assets if a['state'] == 'uploaded'}
    if len(assets) != len(expected) or uploaded != expected:
        raise ValueError('GitHub 檔案清單或 SHA-256 不符，請檢查 Releases。')


def verified_draft(tag, expected):
    # GitHub can return the draft before the uploaded asset metadata is visible.
    for attempt in range(4):
        if attempt:
            time.sleep(2 ** (attempt - 1))
        raw = command('gh', 'api', '--paginate', f'repos/{REPO}/releases?per_page=100',
                      '--jq', f'.[] | select(.tag_name == "{tag}") | {{id, draft, assets}}')
        if not raw:
            continue
        draft = json.loads(raw)
        if draft['draft'] is not True:
            raise ValueError('版本已公開，停止變更。')
        if len(draft['assets']) < len(expected) or any(not a.get('digest') for a in draft['assets']):
            continue
        check_assets(draft, expected)
        return draft['id']
    raise ValueError('無法確認 GitHub 草稿或上傳檔案摘要，請檢查 Releases。')


def verify_refs(source, tag):
    refs = ['refs/heads/main', 'refs/tags/' + tag]
    observed = command('git', 'ls-remote', '--refs', 'origin', *refs)
    if set(observed.splitlines()) != {source + '\t' + ref for ref in refs}:
        raise ValueError('遠端 main 或 SDK 標籤已變更，停止發布。')


def publish(source, version, tag, assets):
    preflight(source, tag)
    if NextVersion.released_version() != version:
        raise ValueError('GitHub SDK 版本已變更，請重新驗證。')
    expected = {p.name: 'sha256:' + digest for p, digest in assets.items()}
    if any(file_digest(path) != digest for path, digest in assets.items()):
        raise ValueError('驗證後發布檔案已被修改，停止推送。')
    print('推送已驗證提交與標籤', source, tag)
    command('git', 'push', '--atomic', '--no-follow-tags', 'origin', source + ':refs/heads/main',
            source + ':refs/tags/' + tag, timeout=600)
    verify_refs(source, tag)
    print('main 與標籤已推送，開始上傳 GitHub Release。')
    command('gh', 'release', 'create', tag, '--repo', REPO, '--verify-tag', '--draft',
            '--title', 'Nexora 2D Windows SDK ' + version, '--notes',
            'Windows x64 DX12 SDK。本機使用端、Zig 離線重建與 DX12 驗證通過。未執行完整跨平台 Actions。',
            *assets, timeout=1200)
    release_id = verified_draft(tag, expected)
    if NextVersion.released_version() != version:
        raise ValueError('上傳期間 SDK 版本已變更，保留草稿。')
    verify_refs(source, tag)
    # Address the exact draft we verified, even if a tag lookup changes.
    release = json.loads(command('gh', 'api', '--method', 'PATCH', f'repos/{REPO}/releases/{release_id}',
                                 '-F', 'draft=false', timeout=300))
    if (release['id'] != release_id or release['tag_name'] != tag or release['draft'] is not False
            or release['prerelease'] is not False):
        raise ValueError('GitHub 未確認正式發布狀態，請檢查 Releases。')
    check_assets(release, expected)
    return release['html_url']


def main(log):
    os.environ.update(GH_REPO=REPO, GH_HOST='github.com', GH_PROMPT_DISABLED='1')
    for tool in ('git.exe', 'gh.exe', 'cmake.exe'):
        if not shutil.which(tool):
            raise ValueError('找不到 ' + tool + '，請先安裝並加入 PATH。')
    BuildLocal.windows_environment()  # Fail before downloading tools or starting the build.
    if command('gh', 'api', 'repos/' + REPO, '--jq', '.permissions.push') != 'true':
        raise ValueError('GitHub CLI 需要 Nexora 寫入權限，請確認 gh auth login。')
    source = source_commit()
    version = NextVersion.released_version()
    tag = NextVersion.PREFIX + version
    preflight(source, tag)
    print('本機驗證', source, tag, '→', REPO, 'main')
    print('來源', source, '版本', tag, file=log)
    zig = zig_executable()
    BuildLocal.run([sys.executable, '-B', '-m', 'unittest', 'discover', '-s', 'Tools/SDK/tests'],
                   os.environ.copy(), log)
    delivery = BuildLocal.build(log, version=version)
    print('驗證獨立使用端，紀錄目錄 =', delivery / 'evidence')
    assets = validate(delivery, version, source, tag, zig, log)
    url = publish(source, version, tag, assets)
    print('發布完成', url, '\nSDK 輸出目錄 =', delivery)
    print(url, file=log)


if __name__ == '__main__':
    if os.name != 'nt':
        sys.exit('請在 Windows x64 執行。')
    BUILD.mkdir(parents=True, exist_ok=True)
    updating = sys.argv[1:] == ['--update-main']
    with (BUILD / 'publish.log').open('w' if updating else 'a', encoding='utf-8', buffering=1) as log:
        try:
            if updating:
                print('先檢查並更新 origin/main。驗證通過後將推送已提交的程式碼並發布新版 SDK。')
                print('記錄檔 =', BUILD / 'publish.log')
                update_main(log)
            elif not sys.argv[1:]:
                main(log)
            else:
                raise ValueError('未知的發布參數。')
        except Exception as error:
            import traceback
            traceback.print_exc(file=log)
            sys.exit(str(error))
