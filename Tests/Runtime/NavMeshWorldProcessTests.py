"""Independent scalar flat-floor/wall and affine oracle for an actual native TickWorld producer."""
import argparse
import json
import math
import random
import struct
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True)
args = parser.parse_args()
rng = random.Random(0x4E415657)
scenarios = []
for n in range(1024):
    q = [rng.uniform(-1, 1) for _ in range(4)]
    norm = math.hypot(*q)
    scenarios.append((rng.uniform(.5, 2.5), [v / norm for v in q]))
payload = '\n'.join(' '.join(map(str, [n, x, *q]))
                    for n, (x, q) in enumerate(scenarios)) + '\n'
result = subprocess.run([args.exe, 'wire'], input=payload, capture_output=True,
                        text=True, timeout=120, check=False)
assert result.returncode == 0, result.stderr
assert len(result.stdout) < 32 * 1024 * 1024
rows = [json.loads(line) for line in result.stdout.splitlines()]
assert len(rows) == 10240


def near(actual, expected, label, tolerance=2e-9):
    assert len(actual) == len(expected), label
    assert all(math.isfinite(a) and abs(a-b) < tolerance
               for a, b in zip(actual, expected)), (label, actual, expected)


def trs(position, q, scale):
    x, y, z, w = q
    norm = math.hypot(x, y, z, w)
    x, y, z, w = [v / norm for v in (x, y, z, w)]
    rotation = [[1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)],
                [2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)],
                [2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)]]
    matrix = [0.] * 16
    for i in range(3):
        for j in range(3):
            matrix[4*j+i] = rotation[i][j]*scale[j]
        matrix[12+i] = position[i]
    matrix[15] = 1.
    return matrix


def compose(a, b):
    return [sum(a[4*k+i]*b[4*j+k] for k in range(4))
            for j in range(4) for i in range(4)]


def local(position, axis, angle, scale):
    f32 = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]
    q = [0., 0., 0., f32(math.cos(angle/2))]
    q[axis] = f32(math.sin(angle/2))
    norm = math.hypot(*q)
    return [*position, *[v/norm for v in q], *scale]


child = local([.25, .5, -.75], 2, .3, [.5, 1.5, 2.])
sentinel = local([7., 8., 9.], 1, .4, [1.25, 2.5, -.75])
child_matrix = trs(child[:3], child[3:7], child[7:])
counts = dict(following=0, blocked=0, idle=0, waiting=0, paused=0, mirrored=0)
for n, (initial_x, q) in enumerate(scenarios):
    x = initial_x
    ground, body = 1, 0
    for phase, row in enumerate(rows[n*10:n*10+10]):
        assert (row['id'], row['phase'], row['tick']) == (n, phase, phase+1)
        dt = .125 if phase == 1 else .25
        if phase in (0, 8):
            status, velocity = 0, [0., 0., 0.]
            counts['idle'] += 1
        elif phase == 3:
            status, velocity, ground, body = 4, [0., 0., 0.], 5, 0
            counts['waiting'] += 1
        elif phase == 4:
            status, velocity = 3, [0., 0., 0.]
            counts['paused'] += 1
        else:
            speed = 2. if phase == 1 else 5.
            requested = speed * dt
            # The explicit fixture has a floor at y=0 and a tall wall at x=4.
            # The real portable controller cancels a blocked horizontal step entirely.
            displacement = 0. if x+requested+.05 >= 4. else requested
            x += displacement
            status = 1 if displacement else 6
            velocity, ground, body = [displacement/dt, 0., 0.], 1, 1
            near(row['requested'], [requested, -9.81*dt*dt, 0.], 'actual requested interval')
            near(row['actual'], [displacement, 0., 0.], 'resolved collision step')
            counts['following' if displacement else 'blocked'] += 1
        if phase in (0, 3, 4, 8):
            assert row['requested'] is None and row['actual'] is None
        assert row['status'] == status
        assert (row['ground'], row['ground_body']) == (ground, body)
        near(row['position'], [x, 0., 4.], 'actual feet; held intervals do not accumulate')
        near(row['velocity'], velocity, 'actual or cleared velocity')
        near(row['root'][:3], [x, 0., 4.], 'World root follows resolved actor')
        near(row['root'][7:], [2., 3., -4.], 'retained mirrored nonuniform scale')
        # Sign is immaterial for the independent orientation/matrix oracle.
        sign = 1. if sum(a*b for a, b in zip(row['root'][3:7], q)) >= 0 else -1.
        near(row['root'][3:7], [sign*v for v in q], 'retained host orientation')
        matrix = trs([x, 0., 4.], q, [2., 3., -4.])
        near(row['world_matrix'], matrix, 'independent root TRS matrix')
        near(row['child_world'], compose(matrix, child_matrix), 'full child affine including shear')
        near(row['child_local'], child, 'child local transform')
        near(row['sentinel'], sentinel, 'unrelated sibling')
        assert row['hierarchy'] == [1, 1, 1]
        assert row['sentinel_components'] == [1, 78, 9]
        assert row['child_light'] == 2.5 and row['scene_active'] == 1
        counts['mirrored'] += 1
assert all(value > 0 for value in counts.values()), counts
print('NAV_WORLD_PROCESS separate_process=1 vectors1024=1 observations10240=1 scalar_motion=1 '
      'actual_motor=1 collision=1 hold=1 no_catchup=1 tick_fence=1 world_transaction=1 '
      'matrix_oracle=1 rotation_scale=1 child_affine=1 child_local=1 hierarchy=1 '
      'sentinel=1 scene_lifecycle=1')
