"""User-launched Windows SDK validation and publication. Never dispatch Actions."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

import BuildLocal
import NextVersion
import VerifyPromotion

ROOT = BuildLocal.ROOT
BUILD = BuildLocal.BUILD
REPO = 'jimlee1972/Nexora'
ZIG = '0.17.1'
ZIG_SHA = 'b03f477a1943673e02aca0f570e8030dffd536ce1f45cbc4d3326ec31159562e'


def command(*args, timeout=120):
    return subprocess.check_output(args, cwd=ROOT, encoding='utf-8', timeout=timeout).strip()


def source_commit():
    urls = {f'https://github.com/{REPO}', f'git@github.com:{REPO}', f'ssh://git@github.com/{REPO}'}
    for flags in ([], ['--push']):
        url = command('git', 'remote', 'get-url', *flags, '--all', 'origin')
        if url.removesuffix('.git') not in urls:
            raise ValueError('origin 必須只指向 github.com/' + REPO)
    dirty = command('git', 'status', '--porcelain', '--untracked-files=normal')
    if dirty:
        raise ValueError('請先提交要發布的修改，或移出無關檔案。未自動加入任何檔案。\n' + dirty)
    if command('git', 'branch', '--show-current') != 'main':
        raise ValueError('請切換到本機 main 分支。未變更目前分支。')
    return command('git', 'rev-parse', 'HEAD')


def fetch_main():
    command('git', 'fetch', '--no-tags', 'origin', 'refs/heads/main:refs/remotes/origin/main',
            timeout=300)
    return command('git', 'rev-parse', '--verify', 'refs/remotes/origin/main^{commit}')


def update_main(log):
    """Run in a separate process so the producer imports the updated Python modules."""
    source = source_commit()
    print('檢查 GitHub main，本機提交 =', source)
    remote = fetch_main()
    if source_commit() != source:
        raise ValueError('檢查期間本機提交已變更，請重新執行。')
    if source == remote:
        result = '已是最新 main'
    else:
        base = command('git', 'merge-base', source, remote)
        if base == remote:
            result = '本機 main 已包含遠端最新版，保留待發布的提交'
        elif base == source:
            command('git', 'merge', '--ff-only', '--no-autostash', '--no-overwrite-ignore',
                    remote, timeout=300)
            if source_commit() != remote:
                raise ValueError('更新後提交不符，停止發布。')
            result = '本機 main 已更新至 ' + remote
        else:
            raise ValueError('本機和遠端 main 各有新提交，請先整合。未自動合併或改寫歷史。')
    print(result)
    print('main', source, remote, result, file=log)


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
        return Path(found)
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
    env = os.environ.copy()
    for key in ('INCLUDE', 'LIB', 'LIBPATH', 'VCINSTALLDIR', 'VCTOOLSINSTALLDIR',
                'WINDOWSSDKDIR', 'VSINSTALLDIR', 'GH_TOKEN', 'GITHUB_TOKEN', 'ZIG_LIB_DIR'):
        env.pop(key, None)
    windows = Path(env['SystemRoot'])
    env['PATH'] = os.pathsep.join(map(str, [zig.parent, Path(shutil.which('cmake.exe')).parent,
                                           Path(sys.executable).parent, windows / 'System32', windows]))
    env['PYTHONDONTWRITEBYTECODE'] = '1'
    env['ZIG_GLOBAL_CACHE_DIR'] = str(temp / 'global')
    env['ZIG_LOCAL_CACHE_DIR'] = str(temp / 'local')
    return env


def validate(delivery, version, source, tag, zig, log):
    archive = delivery / f'Nexora-2D-SDK-Windows-x64-{version}.zip'
    evidence = delivery / 'evidence'
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        temp = Path(tmp)
        sdk = temp / 'SDK 陰陽'
        with zipfile.ZipFile(archive) as zipped:
            zipped.extractall(sdk)
        BuildLocal.run([sys.executable, '-B', '-X', 'utf8', ROOT / 'Tools/SDK/VerifyConsumer.py',
                        '--sdk', sdk, '--archive', archive, '--output', evidence],
                       consumer_env(zig, temp), log)
    receipt = VerifyPromotion.verify(delivery, evidence, source, tag)
    checksum = archive.with_suffix('.zip.sha256')
    if checksum.read_text(encoding='ascii').strip() != receipt['archive_sha256'] + '  ' + archive.name:
        raise ValueError('SDK ZIP 校驗檔內容不符。')
    record = delivery / 'validation.txt'
    record.write_text(f'Windows local SDK consumer PASS\nSource: {source}\nTag: {tag}\n'
                      'No full Actions matrix or hosted toolchain isolation was run.\n'
                      + json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
    return [archive, checksum, delivery / 'sdk.json', record]


def publish(source, version, tag, assets):
    preflight(source, tag)
    if NextVersion.released_version() != version:
        raise ValueError('GitHub SDK 版本已變更，請重新驗證。')
    print('推送已驗證提交與標籤', source, tag)
    command('git', 'push', '--atomic', 'origin', source + ':refs/heads/main',
            source + ':refs/tags/' + tag, timeout=600)
    print('main 與標籤已推送，開始上傳 GitHub Release。')
    command('gh', 'release', 'create', tag, '--repo', REPO, '--verify-tag', '--draft',
            '--title', 'Nexora 2D Windows SDK ' + version, '--notes',
            'Windows x64 DX12 SDK。本機使用端、Zig 離線重建與 DX12 驗證通過。未執行完整跨平台 Actions。',
            *assets, timeout=1200)
    draft = json.loads(command('gh', 'api', '--paginate', f'repos/{REPO}/releases?per_page=100',
                               '--jq', f'.[] | select(.tag_name == "{tag}") | {{draft, assets}}'))
    uploaded = {a['name']: a['digest'] for a in draft['assets'] if a['state'] == 'uploaded'}
    expected = {p.name: 'sha256:' + hashlib.sha256(p.read_bytes()).hexdigest() for p in assets}
    if not draft['draft'] or len(draft['assets']) != len(expected) or uploaded != expected:
        raise ValueError('上傳內容不符，保留草稿供檢查。')
    if command('git', 'ls-remote', '--refs', 'origin', 'refs/heads/main') != source + '\trefs/heads/main':
        raise ValueError('上傳期間 main 已更新，保留草稿。')
    command('gh', 'release', 'edit', tag, '--repo', REPO, '--draft=false', timeout=300)
    return f'https://github.com/{REPO}/releases/tag/{tag}'


def main(log):
    os.environ.update(GH_REPO=REPO, GH_HOST='github.com', GH_PROMPT_DISABLED='1')
    for tool in ('git.exe', 'gh.exe', 'cmake.exe'):
        if not shutil.which(tool):
            raise ValueError('找不到 ' + tool + '，請先安裝並加入 PATH。')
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
                update_main(log)
            elif not sys.argv[1:]:
                main(log)
            else:
                raise ValueError('未知的發布參數。')
        except Exception as error:
            print(error, file=log)
            sys.exit(str(error))
