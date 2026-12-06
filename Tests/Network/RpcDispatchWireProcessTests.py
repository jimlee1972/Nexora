"""Independent nested RPC/NRE1/PRSN/NRC1 writer through actual paired channels and typed peers."""
import argparse
import json
import random
import struct
import subprocess

p = argparse.ArgumentParser()
p.add_argument('--exe', required=True)
a = p.parse_args()

def fnv(data):
    value = 14695981039346656037
    for byte in data:
        value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return value

def schema(identity, fields):
    return fnv(struct.pack('<IH', identity, 1) + b''.join(
        struct.pack('<HBBB', field, wire, required, 0) for field, wire, required in fields))

action_id, scalar_id, rpc_id = 0x31585445, 0x31504341, 0x31435052
action_hash = schema(action_id, [(1, 3, 1), (2, 1, 0), (3, 3, 0), (4, 3, 0)])
scalar_hash = schema(scalar_id, [(1, 1, 0)])
rpc_hash = schema(rpc_id, [(1, 1, 1), (2, 1, 1), (3, 3, 1)])
methods = [(11, 1, 1, 0x1122334455667788, action_id, action_hash),
           (12, 2, 0, 0x2233445566778899, action_id, action_hash),
           (21, 3, 0, 0x445566778899aabb, scalar_id, scalar_hash),
           (31, 3, 0, 0x33445566778899aa, action_id, action_hash)]
registry = fnv(struct.pack('<IHIHH', rpc_id, 1, 60000, 256, 4) + b''.join(
    struct.pack('<HBBQIHQ', method, direction, owner, contract, identity, 1, digest)
    for method, direction, owner, contract, identity, digest in methods))
assert registry == 0x267d57fce396d0e3
texts = [bytes.fromhex(text) for text in ['', '4153434949', '0041', 'c280dfbf',
         'e0a080ed9fbf', 'ee8080efbbbfefbfbf', 'f0908080f48fbfbf', '65cc81e4b8adf09f8eae']]

def snapshot(identity, digest, call, fields):
    return struct.pack('<IIHQQH', 0x4e535250, identity, 1, digest, call, len(fields)) + b''.join(
        struct.pack('<HBI', field, wire, len(payload)) + payload for field, wire, payload in fields)

maximum = (1 << 64) - 1
u32 = (1 << 32) - 1
rng = random.Random(0x52504331)
inputs = []
expected = []
for i in range(768):
    call = [1, maximum, 1 << 63, rng.randrange(1, maximum)][i % 4]
    epoch = [2, maximum, 1 << 63, rng.randrange(2, maximum)][(i // 4) % 4]
    server = (i // 16) % 2
    index = [0, 7, u32 - 1, rng.randrange(u32)][(i // 32) % 4]
    generation = [1, u32, rng.randrange(1, u32)][(i // 128) % 3]
    method = 21 if i % 7 == 0 else 31 if i % 2 else 12 if server else 11
    presence = (i // 7) % 2
    size = 50000 if i == 1 else rng.randrange(129)
    if method == 21:
        fields = [(1, 1, struct.pack('<Q', call))] if presence else []
        arguments = snapshot(scalar_id, scalar_hash, call, fields)
        known, unknown = len(fields), 0
    else:
        seed = (17 if server else 71) + call
        fields = [(1, 3, bytes((n * 37 + n // 251 + seed) & 255 for n in range(size))),
                  (2, 1, struct.pack('<Q', call)), (3, 3, bytes([call % 2])),
                  (4, 3, texts[(call + (0 if server else 3)) % 8]),
                  (999, 3, bytes.fromhex('abcd'))]
        arguments = snapshot(action_id, action_hash, call, fields)
        known, unknown = 4, 1
    outer = snapshot(rpc_id, rpc_hash, call, [(1, 1, struct.pack('<Q', method)),
                     (2, 1, struct.pack('<Q', registry)), (3, 3, arguments)])
    wire = struct.pack('<4sQQIII', b'NRE1', epoch, call, index, generation, len(outer)) + outer
    ack = struct.pack('<4sQQ', b'NRC1', epoch, call)
    inputs.append(' '.join(map(str, [call, size, epoch, server, index, generation, method, presence])))
    expected.append(dict(wire=wire.hex(), ack=ack.hex(), method=method, registry=registry,
                         id=call, fields=known, unknown=unknown))
result = subprocess.run([a.exe, '--wire'], input='\n'.join(inputs) + '\n', capture_output=True,
                        text=True, timeout=30, check=False)
assert result.returncode == 0, result.stderr
assert len(result.stdout) <= 2 * 1024 * 1024
lines = result.stdout.splitlines()
assert len(lines) == len(expected) == 768
for i, (line, value) in enumerate(zip(lines, expected)):
    assert json.loads(line) == value, ('independent RPC nested wire mismatch', i)
print('NETWORK_RPC_PROCESS separate_process=1 actual_channel=1 independent_bytes=1 registry_fnv=1 '
      'nested_prsn=1 nre1=1 nrc1=1 vectors768=1 methods4=1 directions2=1 full_identity=1 '
      'zero_arguments=1 generated_arguments=1 typed_decode=1 exact_ack=1')
