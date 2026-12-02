"""Read/write only a runner-owned evidence root; no build, execution or runner provisioning."""
import argparse
import os
from pathlib import Path
import re
import stat
from SoakEvidence import require


def paths(profile, identifier):
    require(profile in ('smoke', 'soak24h', 'collect'), 'unknown runner profile')
    require(bool(re.fullmatch('[0-9]{1,20}a[1-9][0-9]{0,2}', identifier)), 'invalid run/attempt identifier')
    configured = os.environ.get('NEXORA_SOAK_ROOT') if profile != 'smoke' else os.environ.get('RUNNER_TEMP')
    require(bool(configured) and all(ord(c) >= 32 for c in configured), 'runner-owned NEXORA_SOAK_ROOT required for persistent evidence')
    root = Path(configured)
    require(root.is_absolute() and not root.is_symlink(), 'absolute nonsymlink evidence root required')
    root = root.resolve(strict=True)
    info = root.stat()
    require(stat.S_ISDIR(info.st_mode) and info.st_uid == os.getuid(), 'evidence root must belong to runner account')
    if profile != 'smoke':
        require(info.st_mode & 0o077 == 0, 'persistent root requires owner-only permissions')
        for variable in ('GITHUB_WORKSPACE', 'RUNNER_TEMP'):
            cleanup = os.environ.get(variable)
            if cleanup:
                require(not root.is_relative_to(Path(cleanup).resolve()),
                        'persistent evidence root is inside a runner cleanup directory')
    parent = root / 'nexora-headless-soak'
    if profile != 'collect':
        parent.mkdir(mode=0o700, exist_ok=True)
    require(not parent.is_symlink() and parent.is_dir() and parent.stat().st_uid == os.getuid() and
            parent.stat().st_mode & 0o077 == 0, 'evidence collection directory not protected')
    directory = parent / identifier
    if profile == 'collect':
        require(not directory.is_symlink() and directory.is_dir() and directory.stat().st_uid == os.getuid(),
                'missing owned run evidence')
    else:
        require(not directory.exists(), 'run attempt already has evidence; never resume/overwrite it')
    return parent, directory


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('profile', choices=('smoke', 'soak24h', 'collect'))
    parser.add_argument('identifier')
    args = parser.parse_args()
    parent, directory = paths(args.profile, args.identifier)
    output = os.environ['GITHUB_OUTPUT']
    with open(output, 'a') as stream:
        stream.write(f'parent={parent}\ndirectory={directory}\n')
