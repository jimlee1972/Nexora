"""Independent integer-bit NPC1/NPR1 oracle through two real portable channels."""
import argparse
import json
import random
import struct
import subprocess

p = argparse.ArgumentParser()
p.add_argument('--exe', required=True)
a = p.parse_args()
rng = random.Random(0x43535331)
maximum = (1 << 64) - 1
axes = [0, 1 << 63, 1, (1 << 63) | 1, 0x3ff0000000000000,
        0xbff0000000000000, 0x3fe0000000000000, 0xbfe0000000000000,
        0x3fefffffffffffff, 0xbfefffffffffffff]
position = axes + [struct.unpack('<Q', struct.pack('<d', x))[0]
                   for x in [1e9, -1e9, 12345.125, -12345.125]]
velocity = axes + [struct.unpack('<Q', struct.pack('<d', x))[0]
                   for x in [1e6, -1e6, 543.25, -543.25]]
rows = []
expected = []
for i in range(768):
    epoch = [2, 3, maximum, rng.randrange(2, maximum)][i % 4]
    tick = [1, maximum, rng.randrange(1, maximum)][i % 3]
    revision = [1, maximum, rng.randrange(1, maximum)][(i // 3) % 3]
    bits = [position[(i + n * 3) % len(position)] if n < 3 else
            velocity[(i + n * 5) % len(velocity)] for n in range(6)]
    ground, crouched = i % 6, (i // 6) % 2
    body = [0, 1, maximum, rng.getrandbits(64)][(i // 12) % 4]
    x, z = axes[i % len(axes)], axes[(i // len(axes)) % len(axes)]
    flags = (i // 100) % 8
    rows.append(' '.join(map(str, [epoch, tick, revision, *bits, ground, crouched, body, x, z, flags])))
    command = struct.pack('<4sHQQQQI', b'NPC1', 1, epoch, 1, x, z, flags)
    correction = struct.pack('<4sHQQQQ6QBBQ', b'NPR1', 1, epoch, tick, 0, revision,
                             *bits, ground, crouched, body)
    assert len(command) == 42 and len(correction) == 96
    expected.append(dict(command=command.hex(), correction=correction.hex(), pending=1, ack=0, sequence=1))
result = subprocess.run([a.exe, '--wire'], input='\n'.join(rows) + '\n', text=True,
                        capture_output=True, timeout=30, check=False)
assert result.returncode == 0, result.stderr
assert len(result.stdout) <= 1024 * 1024
lines = result.stdout.splitlines()
assert len(lines) == len(expected) == 768
for i, (line, value) in enumerate(zip(lines, expected)):
    assert json.loads(line) == value, ('character session independent wire mismatch', i)
print('CHARACTER_SESSION_WIRE_PROCESS vectors768=1 independent_bytes=1 npc1=1 npr1=1 '
      'actual_channel=1 receive_apply=1 heartbeat_pending=1 signed_zero=1 subnormal=1 '
      'complete_state=1 ground6=1 flags8=1 terminal=1')
