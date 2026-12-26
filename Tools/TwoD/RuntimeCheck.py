"""Offline checks for a trusted, already staged game and matching GameHost."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import zlib

import PrepareAssets


def sha(path):
    with path.open('rb') as stream:
        digest = hashlib.sha256()
        for block in iter(lambda: stream.read(1048576), b''):
            digest.update(block)
        return digest.hexdigest()


def write(path, data):
    with path.open('x', encoding='utf-8') as stream:
        json.dump(data, stream, indent=2, allow_nan=False)


def capture(raw, output, tick):
    def chunk(name, payload):
        return struct.pack('>I', len(payload))+name+payload+struct.pack('>I', zlib.crc32(name+payload))
    with raw.open('rb') as stream:
        width, height, actual, frame = map(int, stream.readline(128).split())
        if not (0 < width <= 4096 and 0 < height <= 4096 and width*height <= 4194304
                and tick == actual and frame > 0):
            raise ValueError('capture dimensions or tick mismatch')
        pixels = stream.read(width*height*4+1)
        if len(pixels) != width*height*4:
            raise ValueError('capture size mismatch')
    stride = width*4
    rows = b''.join(b'\0'+pixels[i:i+stride] for i in range(0, len(pixels), stride))
    with output.open('xb') as stream:
        stream.write(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0))
                     +chunk(b'IDAT', zlib.compress(rows))+chunk(b'IEND', b''))
    write(output.with_suffix('.frame.json'), dict(tick=tick, frame=frame, width=width, height=height, sha256=sha(output)))


def compare(left, right, tolerance):
    w, h, a = PrepareAssets.png(PrepareAssets.bounded(left))
    x, y, b = PrepareAssets.png(PrepareAssets.bounded(right))
    if (w, h) != (x, y):
        raise ValueError(f'extent differs {(w,h)} vs {(x,y)}')
    count = maximum = 0
    first = None
    for i in range(0, len(a), 4):
        error = max(abs(u-v) for u, v in zip(a[i:i+4], b[i:i+4]))
        maximum = max(maximum, error)
        if error > tolerance:
            count += 1
            if first is None:
                first = [i//4 % w, i//4//w]
    return dict(first_xy=first, differing_pixels=count, maximum_channel_error=maximum)


def summarize(path, frames):
    with path.open(newline='', encoding='ascii') as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != frames or any(int(r['frame']) != i or int(r['tick']) != i for i, r in enumerate(rows, 1)):
        raise ValueError('incomplete frame trace')
    timings = {r['completed']: r['gpu_ms'] for r in rows if r['completed'] != '0' and r['gpu_ms']}
    for row in rows:
        row['gpu_ms'] = timings.get(row['submission'], '')
        del row['completed']
    with path.with_name('frames.csv').open('x', newline='', encoding='ascii') as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    result = {}
    for key in rows[0]:
        if key in ('frame', 'tick', 'submission'):
            continue
        samples = sorted((float(r[key]), int(r['frame'])) for r in rows if r[key])
        n = len(samples)
        if not all(math.isfinite(v) and v >= 0 for v, _ in samples):
            raise ValueError('bad trace value for '+key)
        result[key] = dict(samples=n, p95=samples[math.ceil(.95*n)-1][0], p99=samples[math.ceil(.99*n)-1][0],
                           peak=samples[-1][0], peak_frame=samples[-1][1]) if n else None
    return result


def execute(args):
    command = [str(args.host.resolve(strict=True)), '--run-2d-project', str(args.project.resolve(strict=True))]
    if args.mode == 'validate':
        subprocess.run(command+['--validate-project'], check=True)
        return
    frames = args.tick if args.mode == 'capture' else args.frames
    if not 1 <= frames <= 100000:
        raise ValueError('expected 1..100000 simulation ticks')
    if args.mode == 'record' and args.keys:
        raise ValueError('record uses live game keyboard events')
    if args.mode == 'replay' and not args.keys:
        raise ValueError('replay requires --keys')
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=False)
    command += ['--native', '--backend', 'dx12', '--frames', str(frames), '--save-directory', str(root/'saves'),
                '--report', str(root/'report.json')]
    contract = dict(project=sha(args.project), host=sha(args.host), frames=frames, scenario=args.scenario)
    for flag, path in [('fixture', args.fixture), ('keys', args.keys)]:
        if path:
            contract[flag] = sha(path)
            command += ['--'+flag, str(path.resolve())]
    if args.mode == 'benchmark':
        command += ['--trace', str(root/'submissions.csv')]
    if args.mode == 'capture':
        command += ['--capture-tick', str(frames), '--capture-rgba', str(root/'frame.rgba')]
    if args.mode == 'record':
        command += ['--record-keys', str(root/'keys.txt')]
    with (root/'game.log').open('xb') as log:
        subprocess.run(command, stderr=log, check=True)
    if args.mode == 'record':
        contract['keys'] = sha(root/'keys.txt')
    write(root/'contract.json', contract)
    if args.mode == 'capture':
        capture(root/'frame.rgba', root/'frame.png', frames)
    if args.mode == 'benchmark':
        write(root/'metrics.json', summarize(root/'submissions.csv', frames))
    if args.mode in ('record', 'replay'):
        with (root/'game.log').open(encoding='utf-8', errors='replace') as stream:
            states = [line.strip().split()[1:] for line in stream if line.startswith('NX_STATE ')]
        if len(states) != frames or any(not row or int(row[0]) != i for i, row in enumerate(states, 1)):
            raise ValueError('missing game state samples')
        write(root/'states.json', states)
        if args.mode == 'replay' and args.baseline:
            if contract != json.loads((args.baseline/'contract.json').read_text()):
                raise ValueError('replay inputs or version differ')
            expected = json.loads((args.baseline/'states.json').read_text())
            for index in range(max(len(expected), len(states))):
                if expected[index:index+1] != states[index:index+1]:
                    raise ValueError(f'first state difference at tick {index+1}: {expected[index:index+1]} vs {states[index:index+1]}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest='mode', required=True)
    diff = modes.add_parser('compare')
    diff.add_argument('left', type=Path)
    diff.add_argument('right', type=Path)
    diff.add_argument('--tolerance', type=int, default=0)
    for name in ('validate', 'run', 'benchmark', 'capture', 'replay', 'record'):
        mode = modes.add_parser(name)
        mode.add_argument('--host', type=Path, required=True)
        mode.add_argument('--project', type=Path, required=True)
        if name == 'validate':
            continue
        mode.add_argument('--output', type=Path, required=True)
        mode.add_argument('--fixture', type=Path)
        mode.add_argument('--keys', type=Path)
        mode.add_argument('--scenario', default='default')
        if name == 'capture':
            mode.add_argument('--tick', type=int, required=True)
        else:
            mode.add_argument('--frames', type=int, default=600)
        if name == 'replay':
            mode.add_argument('--baseline', type=Path)
    args = parser.parse_args()
    if args.mode == 'compare':
        if not 0 <= args.tolerance <= 255:
            parser.error('invalid tolerance')
        result = compare(args.left, args.right, args.tolerance)
        print(json.dumps(result))
        return int(bool(result['differing_pixels']))
    execute(args)


if __name__ == '__main__':
    raise SystemExit(main())
