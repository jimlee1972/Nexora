"""Independent scalar/backpressure/LE/CRC oracle plus a separate native decoder process."""
import argparse
import copy
import json
import random
import struct
import subprocess
import zlib

p = argparse.ArgumentParser()
p.add_argument('--exe', required=True)
args = p.parse_args()
mask = (1 << 64)-1
rng = random.Random(0x53504558)
seeds = [0, 1, mask] + [rng.getrandbits(64) for _ in range(253)]


def mix(v):
    v = (v+0x9e3779b97f4a7c15) & mask
    v = ((v ^ (v >> 30))*0xbf58476d1ce4e5b9) & mask
    v = ((v ^ (v >> 27))*0x94d049bb133111eb) & mask
    return v ^ (v >> 31)


table = [(10, 0, 0, [0., 0., 0., 0., 0., 0., 0.]),
         (20, 0, 0, [1., 0., 0., 2., 1., 0., 0.]),
         (30, 0, 0, [0., 0., 1., 3., 0., 0., 1.])]


def checksum(packet):
    return zlib.crc32(packet[:12]+b'\0'*4+packet[16:]) & 0xffffffff


def encode(e):
    payload = e['policy_id']
    for agent, values in e['before']:
        payload += struct.pack('<QI', agent, len(values))+struct.pack('<'+'f'*len(values), *values)
    for action, mode, flags, values in e['actions']:
        payload += struct.pack('<IB3xI7d', action, mode, flags, *values)
    for agent, values, reward in e['after']:
        payload += struct.pack('<QI', agent, len(values))+struct.pack('<'+'f'*len(values), *values)+struct.pack('<d', reward)
    flags = int(e['step'] != 0) | (int(e['done']) << 1) | (int(e['truncated']) << 2)
    header = struct.pack('<4sHHII8Q4I', b'NXSP', 1, flags, 96+len(payload), 0,
                         e['world'], e['epoch'], e['seed'], e['version'], e['step'], e['environment_tick'],
                         e['observation_tick'] or 0, e['policy_tick'] or 0,
                         len(e['policy_id']), len(e['before']), len(e['after']), 0)
    packet = header+payload
    return packet[:12]+struct.pack('<I', checksum(packet))+packet[16:]


def decode(packet):
    assert len(packet) >= 96
    h = struct.unpack_from('<4sHHII8Q4I', packet)
    magic, version, flags, size, crc = h[:5]
    assert magic == b'NXSP' and version == 1 and flags & ~7 == 0 and size == len(packet)
    assert crc == checksum(packet) and h[16] == 0
    e = dict(world=h[5], epoch=h[6], seed=h[7], version=h[8], step=h[9], environment_tick=h[10],
             observation_tick=h[11] if flags & 1 else None, policy_tick=h[12] if flags & 1 else None,
             done=bool(flags & 2), truncated=bool(flags & 4))
    length, before, after = h[13:16]
    position = 96
    e['policy_id'] = packet[position:position+length]
    position += length

    def row():
        nonlocal position
        agent, dimensions = struct.unpack_from('<QI', packet, position)
        position += 12
        values = list(struct.unpack_from('<'+'f'*dimensions, packet, position))
        position += dimensions*4
        return agent, values

    e['before'] = [row() for _ in range(before)]
    e['actions'] = []
    for _ in range(before):
        action, mode, action_flags, *values = struct.unpack_from('<IB3xI7d', packet, position)
        assert packet[position+5:position+8] == b'\0'*3
        position += 68
        e['actions'].append((action, mode, action_flags, values))
    e['after'] = []
    for _ in range(after):
        agent, values = row()
        reward = struct.unpack_from('<d', packet, position)[0]
        position += 8
        e['after'].append((agent, values, reward))
    assert position == len(packet)
    return e


expected = []
for n, base in enumerate(seeds):
    worlds = [dict(seed=mix((mix(base)+i+1) & mask), phase=0, step=0, positions=None,
                   frame=None, frame_tick=None, policy_tick=None, decision_tick=None,
                   actions=None, dispatch_tick=None, ready=None, final_consumed=False) for i in range(3)]
    cursor = 0
    limit = 3+(base & 1)
    for tick in range(512):
        charged = sum(w['phase'] in [1, 3, 5] for w in worlds)
        scanned = serviced = 0
        while scanned < 3 and serviced < 2:
            index = cursor
            cursor = (cursor+1) % 3
            scanned += 1
            w = worlds[index]
            phase = w['phase']
            if phase in [6, 7]:
                continue
            serviced += 1
            if w['ready'] is not None:
                continue
            if phase in [0, 2, 4] and charged == 2:
                continue
            if phase == 0:
                w['positions'] = [w['seed'] % 7-3, (w['seed'] >> 3) % 7-3]
                w['dispatch_tick'] = tick
                w['phase'] = 1
                charged += 1
            elif phase in [1, 5]:
                after = [(agent, [float(w['positions'][i]), 1. if i == 0 else -1.],
                          w['positions'][i]*.5+w['step']*.25) for i, agent in enumerate([11, 29])]
                done = w['step'] == 4
                truncated = not done and w['step'] == limit
                e = dict(world=index+1, epoch=1, seed=w['seed'], version=7, policy_id=b'common-policy',
                         step=w['step'], environment_tick=w['dispatch_tick'],
                         observation_tick=w['frame_tick'] if phase == 5 else None,
                         policy_tick=w['policy_tick'] if phase == 5 else None,
                         before=copy.deepcopy(w['frame']) if phase == 5 else [],
                         actions=copy.deepcopy(w['actions']) if phase == 5 else [],
                         after=after, done=done, truncated=truncated)
                w['ready'] = encode(e)
                w['frame'] = [(agent, values) for agent, values, _ in after]
                w['frame_tick'] = w['dispatch_tick']
                w['decision_tick'] = None
                w['actions'] = None
                w['phase'] = 6 if done else 7 if truncated else 2
                charged -= 1
            elif phase == 2:
                w['decision_tick'] = tick
                actions = []
                for _, (x, y) in w['frame']:
                    scores = [0, max(0, 2*x-y), max(0, -x+2*y)]
                    actions.append(table[(scores.index(max(scores))+index) % 3])
                w['actions'] = actions
                w['phase'] = 3
                charged += 1
            elif phase == 3:
                w['policy_tick'] = w['decision_tick']
                w['phase'] = 4
                charged -= 1
            elif phase == 4:
                for i, action in enumerate(w['actions']):
                    w['positions'][i] += 1 if action[0] == 20 else -1 if action[0] == 30 else 0
                w['step'] += 1
                w['dispatch_tick'] = tick
                w['phase'] = 5
                charged += 1
            else:
                raise AssertionError(phase)
        assert 0 <= charged <= 2
        for i, w in enumerate(worlds):
            if (tick+i+1) % 4 or w['ready'] is None:
                continue
            packet = w['ready']
            e = decode(packet)
            assert encode(e) == packet
            expected.append(dict(n=n, tick=tick, world=i+1, packet=packet.hex()))
            w['ready'] = None
            w['final_consumed'] = e['done'] or e['truncated']
        if all(w['final_consumed'] for w in worlds):
            break
    else:
        raise AssertionError('reference recording cohort failed to finish')

result = subprocess.run([args.exe, 'wire'], input='\n'.join(map(str, seeds))+'\n',
                        capture_output=True, text=True, timeout=150, check=False)
assert result.returncode == 0, result.stderr
assert len(result.stdout) < 32*1024*1024
actual = [json.loads(line) for line in result.stdout.splitlines()]
assert len(actual) == len(expected) == sum(3*(4+(s & 1)) for s in seeds)
for a, e in zip(actual, expected):
    assert a == e, (a, e)
    packet = bytes.fromhex(a['packet'])
    assert encode(decode(packet)) == packet

# Independently create valid decoder inputs, including agent set changes, finite IEEE edge bits,
# opaque policy bytes, action ID0, all movement modes, empty terminal frames and MAX clocks.
positives = [bytes.fromhex(r['packet']) for r in expected[:24]]
for n in range(128):
    step = n % 2 == 1
    done = n % 7 == 0
    before = [(i+1, [-0., struct.unpack('<f', b'\x01\x00\x00\x00')[0], 1.]) for i in range(1+n % 4)] if step else []
    actions = [(0 if i == 0 else 20, n % 3, 0xffffffff,
                [-0., float.fromhex('0x0.0000000000001p-1022'), 1e100, -0., -.25, .5, -0.])
               for i in range(len(before))]
    after = [] if done and n % 3 == 0 else [(90+i, [float(i), -0.], -0. if i == 0 else i*.25) for i in range(1+n % 3)]
    e = dict(world=mask-n, epoch=mask, seed=rng.getrandbits(64), version=7,
             policy_id=b'\xff'*(1+n % 128), step=n+1 if step else 0,
             observation_tick=mask-3 if step else None, policy_tick=mask-2 if step else None,
             environment_tick=mask, before=before, actions=actions, after=after, done=done,
             truncated=step and not done and n % 5 == 0)
    positives.append(encode(e))
base = next(bytes.fromhex(r['packet']) for r in expected if decode(bytes.fromhex(r['packet']))['step'] == 1)
h = struct.unpack_from('<4sHHII8Q4I', base)
row = 96+h[13]
action = row+40
after = action+136
negatives = [base[:n] for n in range(len(base))]


def mutate(offset, fmt, value):
    data = bytearray(base)
    struct.pack_into(fmt, data, offset, value)
    struct.pack_into('<I', data, 12, checksum(data))
    negatives.append(bytes(data))


for offset, fmt, value in [(0, '<I', 0), (4, '<H', 2), (6, '<H', 0x81), (6, '<H', 7),
                           (8, '<I', len(base)+1), (16, '<Q', 0), (24, '<Q', 0), (40, '<Q', 0),
                           (48, '<Q', 0), (48, '<Q', 1000001), (64, '<Q', h[12]), (72, '<Q', h[10]),
                           (80, '<I', 0), (80, '<I', 129), (84, '<I', 1025), (84, '<I', 0),
                           (88, '<I', 1025), (88, '<I', 0), (92, '<I', 1), (96, '<B', 0),
                           (row, '<Q', 0), (row+20, '<Q', 11), (row+8, '<I', 0), (row+8, '<I', 257),
                           (row+12, '<I', 0x7fc00000), (action+4, '<B', 3), (action+6, '<B', 1),
                           (action+36, '<d', -1.), (action+12, '<Q', 0x7ff0000000000000),
                           (after+28, '<Q', 11), (after+20, '<Q', 0x7ff8000000000000)]:
    mutate(offset, fmt, value)
bad = bytearray(base)
bad[12] ^= 1
negatives.append(bytes(bad))
tail = bytearray(base+b'\0')
struct.pack_into('<I', tail, 8, len(tail))
struct.pack_into('<I', tail, 12, checksum(tail))
negatives.append(bytes(tail))
inputs = positives+negatives
result = subprocess.run([args.exe, 'decode'], input='\n'.join(b.hex() if b else '-' for b in inputs)+'\n',
                        capture_output=True, text=True, timeout=90, check=False)
assert result.returncode == 0, result.stderr
lines = result.stdout.splitlines()
assert len(lines) == len(inputs)
assert lines[:len(positives)] == ['Y '+b.hex() for b in positives]
assert lines[len(positives):] == ['N']*len(negatives)
print('SELF_PLAY_EXPERIENCE_PROCESS separate_process=1 cohorts256=1 worlds3=1 exact_packet_transcript=1 '
      'independent_phase_backpressure=1 scalar_seed_actions_rewards=1 before_after=1 three_capture_clocks=1 '
      'reset_done_truncated=1 independent_le_crc=1 native_decoder_goldens=1 malformed_matrix=1 '
      'opaque_policy_bytes=1 finite_ieee_bits=1 agent_set_changes=1 no_engine_import=1')
