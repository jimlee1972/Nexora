"""Explicit/manual runner; one child, one source, bounded evidence, no resume or automatic build."""
import argparse
from datetime import datetime, timezone
import hashlib
import os
from pathlib import Path
import select
import subprocess
import sys
import time
import uuid
from SoakEvidence import MAX_LINE_BYTES, MAX_TRACE_BYTES, Validator, strict_json, require
import json


def digest(path):
    require(path.is_file() and path.stat().st_size <= 128 * 1024 * 1024, 'invalid executable artifact')
    value = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(65536), b''):
            value.update(block)
    return value.hexdigest()


def source(repo):
    subprocess.run(['git', '-C', str(repo), 'diff', 'HEAD', '--quiet', '--ignore-submodules=all'], check=True)
    return subprocess.check_output(['git', '-C', str(repo), 'rev-parse', 'HEAD'], text=True).strip()


def write_json(path, value):
    temporary = path.with_suffix('.tmp')
    temporary.write_text(json.dumps(value, sort_keys=True, allow_nan=False) + '\n')
    os.replace(temporary, path)


def run(args):
    repo = Path(__file__).resolve().parents[2]
    sha = source(repo)
    require(args.source_sha is None or args.source_sha == sha, 'source changed before execution')
    validator = Validator(sha, args.seconds, args.profile)
    exe = Path(args.exe).resolve(strict=True)
    before = digest(exe)
    name = args.run_name or uuid.uuid4().hex
    require(name.isalnum() and len(name) <= 64, 'invalid evidence run name')
    directory = Path(args.output).resolve() / name
    directory.mkdir(parents=True, exist_ok=False, mode=0o700)
    trace = directory / 'trace.jsonl'
    metadata = {'schema': 1, 'source_sha': sha, 'executable_sha256': before,
                'profile': args.profile, 'seconds': args.seconds,
                'started_utc': datetime.now(timezone.utc).isoformat()}
    write_json(directory / 'metadata.json', metadata)
    child = None
    try:
        with trace.open('xb') as output, (directory / 'stderr.log').open('xb') as errors:
            child = subprocess.Popen([str(exe), str(args.seconds), '5000' if args.profile == 'soak24h' else '1000'],
                                     stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            pending = bytearray()
            deadline = time.monotonic() + args.seconds + 30
            progress = time.monotonic()
            total = 0
            error_bytes = 0
            channels = [child.stdout, child.stderr]
            while channels:
                require(time.monotonic() <= deadline and time.monotonic() - progress <= 30,
                        'native run/dead-progress deadline')
                readable, _, _ = select.select(channels, [], [], 1)
                if not readable:
                    continue
                if child.stderr in readable:
                    error = os.read(child.stderr.fileno(), 8192)
                    if not error:
                        channels.remove(child.stderr)
                    else:
                        error_bytes += len(error)
                        require(error_bytes <= 65536, 'native stderr exceeded evidence cap')
                        errors.write(error)
                if child.stdout not in readable:
                    continue
                block = os.read(child.stdout.fileno(), 8192)
                if not block:
                    channels.remove(child.stdout)
                    continue
                pending.extend(block)
                while b'\n' in pending:
                    line, _, rest = pending.partition(b'\n')
                    pending = bytearray(rest)
                    require(len(line) <= MAX_LINE_BYTES, 'oversized native checkpoint')
                    record = strict_json(line.decode('utf-8'))
                    envelope = {'observer_ns': time.monotonic_ns(), 'native': record}
                    if validator.start is None:
                        require(record.get('pid') == child.pid, 'foreign native process identity')
                        status = Path(f'/proc/{child.pid}/stat').read_text()
                        ticks = int(status[status.rfind(')') + 1:].split()[19])
                        require(record.get('start_ticks') == ticks and record.get('boot_id') ==
                                Path('/proc/sys/kernel/random/boot_id').read_text().strip(), 'native identity mismatch')
                    validator.accept(envelope)
                    encoded = (json.dumps(envelope, sort_keys=True, allow_nan=False) + '\n').encode()
                    total += len(encoded)
                    require(total <= MAX_TRACE_BYTES, 'evidence storage cap')
                    output.write(encoded)
                    output.flush()
                    progress = time.monotonic()
                require(len(pending) <= MAX_LINE_BYTES, 'unframed native output exceeded cap')
            code = child.wait(timeout=5)
            require(not pending, 'truncated native output')
            if code == 77 and validator.start is None:
                write_json(directory / 'summary.json', {'schema': 1, 'status': 'skipped', 'reason': 'DTLS backend unavailable'})
                return 77
            require(code == 0, 'native process failed')
            require(source(repo) == sha and digest(exe) == before, 'source/executable changed during run')
            report = validator.finish()
            report['trace_sha256'] = hashlib.sha256(trace.read_bytes()).hexdigest()
            report['executable_sha256'] = before
            write_json(directory / 'summary.json', report)
            print(json.dumps({'evidence': str(directory), 'status': report['status'],
                              'continuous_24h': report['continuous_24h']}), flush=True)
            return 0
    except Exception:
        write_json(directory / 'summary.json', {'schema': 1, 'status': 'failed', 'full_m12_accepted': False})
        raise
    finally:
        if child:
            if child.poll() is None:
                child.kill()
            child.wait(timeout=5)
            child.stdout.close()
            child.stderr.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', required=True)
    parser.add_argument('--seconds', type=int, default=3)
    parser.add_argument('--profile', choices=('smoke', 'soak24h'), default='smoke')
    parser.add_argument('--source-sha')
    parser.add_argument('--output', required=True)
    parser.add_argument('--run-name')
    args = parser.parse_args()
    try:
        return run(args)
    except Exception as error:
        print(f'soak evidence rejected: {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
