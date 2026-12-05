#!/usr/bin/env python3
"""Native-CI-only cross-process NXMF1 oracle; no engine codec/hash used for expectations."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib


def fnv(data):
    value = 14695981039346656037
    for byte in data:
        value = ((value ^ byte) * 1099511628211) & 0xffffffffffffffff
    return value


def check(exe):
    with tempfile.TemporaryDirectory(prefix='nexora-motion-packet-') as temporary:
        path = Path(temporary) / 'table.nxmf'
        written = subprocess.run([exe, '--write', str(path)], capture_output=True, text=True,
                                 check=True, timeout=90)
        assert written.stdout.strip() == 'PACKET_WRITTEN'
        actual = path.read_bytes()
        nps = Path(str(path) + '.nps').read_bytes()
        assert nps[:4] == b'NPS1'
        # Independent canonical root curve identity (v1, duration1, two endpoint keys).
        root = struct.pack('<IdI', 1, 1.0, 2)
        root += struct.pack('<dfff', 0.0, 0, 0, 0) + struct.pack('<dfff', 1.0, 1, 0, 0)
        weights = struct.pack('<9f', *([1] * 9))
        rows = b''
        for time, trajectory in [(0, .25), (1, 0)]:
            rows += struct.pack('<QfQ9f', 9, time, 0x1000000000000001,
                                0, 0, 0, 0, 0, 0, trajectory, 0, 0)
        table = struct.pack('<III', 1, 7, 9) + weights + struct.pack('<I', 2) + rows
        header = struct.pack('<IIQIIIIIIIIfIQ', 0x464d584e, 1, 264, 0, 0,
                             1, 1, 1, 1, 7, 2, .125, 9, fnv(table))
        expected = bytearray(header + struct.pack('<i', -1) +
                             struct.pack('<QdQQII', 9, 1, fnv(nps), fnv(root), 0, 0) +
                             struct.pack('<If', 0, .25) + weights + rows)
        assert len(header) == 64 and len(expected) == 264
        struct.pack_into('<I', expected, 16, zlib.crc32(expected))
        assert actual == expected, 'NXMF1 bytes differ from independent field/CRC/hash oracle'
        read = subprocess.run([exe, '--read', str(path)], capture_output=True, text=True,
                              check=True, timeout=90)
        assert read.stdout.strip() == 'PACKET_READ loaded_work0=1 source_match=1 canonical=1'
        expected[-1] ^= 1
        path.write_bytes(expected)
        bad = subprocess.run([exe, '--read', str(path)], capture_output=True, text=True, timeout=90)
        assert bad.returncode != 0 and 'process packet refused' in bad.stderr
    print('MOTION_FEATURE_PACKET_PROCESS separate_process=1 filesystem=1 independent_bytes=1 '
          'python_crc=1 table_fnv=1 poses_fnv=1 root_fnv=1 loaded_work0=1 corruption_refused=1')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', required=True)
    check(parser.parse_args().exe)
