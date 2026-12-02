#!/usr/bin/env python3
"""Translate the canonical C header before running a Zig ABI test (Zig 0.17+)."""

import argparse
from pathlib import Path
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--zig', required=True)
    parser.add_argument('--header', type=Path, required=True)
    parser.add_argument('--include', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--cxx')
    parser.add_argument('--sysroot')
    parser.add_argument('arguments', nargs=argparse.REMAINDER)
    args = parser.parse_args()
    arguments = args.arguments
    if arguments[:1] == ['--']:
        arguments = arguments[1:]
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    translated = output / 'c.zig'
    # Regenerate at test time so included headers can never leave stale ABI evidence.
    translate = [args.zig, 'translate-c', '-lc', '-I', str(args.include),
                 '--cache-dir', str(output / 'cache'),
                 '--global-cache-dir', str(output.parent / 'zig-c-abi-global-cache')]
    if args.sysroot:
        translate.extend(['--sysroot', args.sysroot])
    with translated.open('w', encoding='utf-8') as stream:
        subprocess.run([*translate, str(args.header)], stdout=stream, check=True)
    arguments = ['--dep', 'c', *arguments, f'-Mc={translated}']
    if args.cxx:
        command = [sys.executable, str(Path(__file__).with_name('RunZigTestWithHostLinker.py')),
                   '--zig', args.zig, '--cxx', args.cxx, '--output-dir', str(output)]
        if args.sysroot:
            command.extend(['--sysroot', args.sysroot])
        command.extend(['--', *arguments])
    else:
        command = [args.zig, 'test', *arguments]
    return subprocess.run(command).returncode


if __name__ == '__main__':
    try:
        sys.exit(main())
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode if error.returncode > 0 else 1)
