"""Fast-forward the local SDK checkout without starting a build or publishing."""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
REPO = 'jimlee1972/Nexora'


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
        raise ValueError('請先提交修改，或移出無關檔案。未自動加入任何檔案。\n' + dirty)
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
            result = '本機 main 已包含遠端最新版，保留本機提交'
        elif base == source:
            command('git', 'merge', '--ff-only', '--no-autostash', '--no-overwrite-ignore',
                    remote, timeout=300)
            if source_commit() != remote:
                raise ValueError('更新後提交不符，停止執行。')
            result = '本機 main 已更新至 ' + remote
        else:
            raise ValueError('本機和遠端 main 各有新提交，請先整合。未自動合併或改寫歷史。')
    print(result)
    print('main', source, remote, result, file=log)


if __name__ == '__main__':
    output = ROOT / 'build/windows-sdk'
    output.mkdir(parents=True, exist_ok=True)
    with (output / 'update.log').open('w', encoding='utf-8', buffering=1) as log:
        try:
            update_main(log)
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            print(error, file=log)
            sys.exit(str(error))
