"""Independent rotation-matrix interval oracle over a manually built native producer."""
import argparse,bisect,json,math,random,struct,subprocess,zlib
p=argparse.ArgumentParser();p.add_argument('--exe',required=True);args=p.parse_args()
f32=lambda x:struct.unpack('<f',struct.pack('<f',x))[0]
def unit(q):
    norm=math.hypot(math.hypot(q[0],q[1]),math.hypot(q[2],q[3]));return [x/norm for x in q]
def canonical(q):
    q=list(map(f32,unit(q)))
    for x in q[::-1]:
        if x:
            if x<0:q=[-v for v in q]
            break
    return [0.0 if v==0 else v for v in q]
def matrix(q):
    x,y,z,w=unit(q)
    return [[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],
            [2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],
            [2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]]
def mul(a,b):return [[sum(a[i][k]*b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
def inverse(a):return [list(x) for x in zip(*a)]
identity=[[1.,0.,0.],[0.,1.,0.],[0.,0.,1.]]
def power(a,n):
    # Integer matrix powers; no quaternion product or root-track implementation is imported.
    result=identity
    while n:
        if n%2:result=mul(result,a)
        a=mul(a,a);n//=2
    return result
def fractional(rotation,t):
    skew=[rotation[2][1]-rotation[1][2],rotation[0][2]-rotation[2][0],rotation[1][0]-rotation[0][1]]
    length=math.hypot(*skew);cosine=max(-1,min(1,(sum(rotation[i][i] for i in range(3))-1)/2))
    angle=math.atan2(length/2,cosine)
    if angle<1e-12:return identity
    if length>1e-9:axis=[v/length for v in skew]
    else:
        pivot=max(range(3),key=lambda i:rotation[i][i]);axis=[0.,0.,0.]
        axis[pivot]=math.sqrt(max(0,(rotation[pivot][pivot]+1)/2))
        for k in range(3):
            if k!=pivot:axis[k]=(rotation[pivot][k]+rotation[k][pivot])/(4*axis[pivot])
        norm=math.hypot(*axis);axis=[v/norm for v in axis]
        for v in axis[::-1]:
            if abs(v)>1e-12:
                if v<0:axis=[-v for v in axis]
                break
    x,y,z=axis;s=math.sin(angle*t);c=math.cos(angle*t);v=1-c
    return [[c+x*x*v,x*y*v-z*s,x*z*v+y*s],[y*x*v+z*s,c+y*y*v,y*z*v-x*s],[z*x*v-y*s,z*y*v+x*s,c+z*z*v]]
def interpolate(a,b,t):return mul(a,fractional(mul(inverse(a),b),t))
def sample(keys,time):
    if time<=keys[0][0]:return matrix(keys[0][1])
    if time>=keys[-1][0]:return matrix(keys[-1][1])
    at=bisect.bisect_right([k[0] for k in keys],time);left,right=keys[at-1],keys[at]
    return interpolate(matrix(left[1]),matrix(right[1]),(time-left[0])/(right[0]-left[0]))

random_source = random.Random(0x4F425356)
scenarios, inputs = [], []
for n in range(1024):
    q = list(map(f32, unit([random_source.uniform(-1, 1) for _ in range(4)])))
    first = random_source.uniform(.25, .75)
    yaw = random_source.uniform(-2, 2)
    scenarios.append((q, first, yaw))
    inputs.append(' '.join(map(str, [n, *q, first, yaw])))
result = subprocess.run([args.exe, 'wire'], input='\n'.join(inputs)+'\n',
                        capture_output=True, text=True, timeout=120, check=False)
assert result.returncode == 0, result.stderr
assert len(result.stdout) < 64*1024*1024
lines = [json.loads(line) for line in result.stdout.splitlines()]
assert len(lines) == 11265 and lines[0]['setup'] == 1
setup, rows = lines[0], lines[1:]
raws = [bytes.fromhex(x) for x in setup['raw']]
assert len(raws) == 3
assert all(len(raw) == 1180 and struct.unpack_from('<4I', raw) == (0x3153504e, 1, 3, 17)
           for raw in raws)
identity4 = [float(i == j) for i in range(4) for j in range(4)]
def near(a, b, what, tolerance=3e-4):
    assert len(a) == len(b) and max(abs(x-y) for x, y in zip(a, b)) < tolerance, what
def near_rotation(a, b, what):
    near([v for row in a for v in row], [v for row in b for v in row], what, 6e-5)
def scalar_key(c, frame, joint, channel):
    raw = raws[c-1]
    low = struct.unpack_from('<f', raw, 16+joint*48+channel*4)[0]
    high = struct.unpack_from('<f', raw, 16+joint*48+(channel+6)*4)[0]
    offset = channel*2 if channel < 3 else 14+(channel-3)*2
    value = struct.unpack_from('<H', raw, 160+(frame*3+joint)*20+offset)[0]
    return f32(low+(high-low)*(value/65535))
def qkey(c, frame, joint):
    return [f32(v/32767) for v in struct.unpack_from('<4h', raws[c-1], 160+(frame*3+joint)*20+6)]
def duration(c):
    return .5 if c == 3 else 1.
def phase(c, time):
    return min(.5, max(0., time)) if c == 3 else time % duration(c)
def matrix4product(a, b):
    return [f32(sum(a[i*4+k]*b[k*4+j] for k in range(4))) for i in range(4) for j in range(4)]
def local_at(c, time, joint):
    frame = phase(c, time)/duration(c)*16
    left = int(frame)
    right = min(16, left+1)
    t = frame-left
    channels = [f32(scalar_key(c, left, joint, k)+
                    (scalar_key(c, right, joint, k)-scalar_key(c, left, joint, k))*t)
                for k in range(6)]
    rotation = interpolate(matrix(qkey(c, left, joint)), matrix(qkey(c, right, joint)), t)
    return channels[:3], rotation, channels[3:]
def local_matrix(position, rotation, scale):
    value = [0.]*16
    for i in range(3):
        for j in range(3):
            value[i*4+j] = f32(rotation[i][j]*scale[j])
        value[i*4+3] = position[i]
    value[15] = 1.
    return value
def globals_at(c, time, neutral=True):
    matrices = []
    for joint in range(3):
        position, rotation, scale = local_at(c, time, joint)
        if joint == 0:
            position = [0., 0., 0.]
            if neutral:
                rotation = identity
        local = local_matrix(position, rotation, scale)
        matrices.append(local if joint == 0 else matrix4product(matrices[joint-1], local))
    return matrices
def points_at(c, time, neutral=True):
    return [[m[3], m[7], m[11]] for m in globals_at(c, time, neutral)]
def pack_features(points, previous, seconds, trajectory):
    positions = [f32(value-origin) for point in points for value, origin in zip(point, points[0])]
    before = [f32(value-origin) for point in previous for value, origin in zip(point, previous[0])]
    velocity = [f32((a-b)/seconds) for a, b in zip(positions, before)]
    return positions+velocity+list(trajectory)
def translation_path(c, time):
    d = duration(c)
    cycle = 0 if c == 3 else math.floor(time/d)
    frame = min(16., (time-cycle*d)/d*16)
    left = int(frame)
    right = min(16, left+1)
    return [cycle*(scalar_key(c, 16, 0, k)-scalar_key(c, 0, 0, k))+
            scalar_key(c, left, 0, k)+
            (scalar_key(c, right, 0, k)-scalar_key(c, left, 0, k))*(frame-left)
            for k in range(3)]
def displacement(c, begin, end):
    return [f32(b-a) for a, b in zip(translation_path(c, begin), translation_path(c, end))]
def fnv(data):
    value = 14695981039346656037
    for byte in data:
        value = ((value ^ byte)*1099511628211) & 0xffffffffffffffff
    return value
def packet(hexadecimal, neutral):
    raw = bytes.fromhex(hexadecimal)
    header = struct.unpack_from('<IIQIIIIIIIIfIQ', raw)
    magic, version, size, crc, flags, rig, clips, joints, horizons, schema, count, step, dimensions, fingerprint = header
    assert (magic, version, flags) == (0x464d584e, 2 if neutral else 1, 1 if neutral else 0)
    assert (size, rig, clips, joints, horizons, schema, count, step, dimensions) == (len(raw), 3, 3, 3, 1, 19, 49, .125, 21)
    assert len(raw) == 64+rig*4+clips*40+joints*4+horizons*4+dimensions*4+count*(20+dimensions*4)
    canonical_crc = bytearray(raw)
    canonical_crc[16:20] = b'\0'*4
    assert zlib.crc32(canonical_crc) == crc
    at = 64
    assert struct.unpack_from('<3i', raw, at) == (-1, 0, 1)
    at += 12
    for c in range(1, 4):
        key, d, pose_hash, root_hash, looping, reserved = struct.unpack_from('<QdQQII', raw, at)
        at += 40
        root_bytes = struct.pack('<IdI', 1, duration(c), 17)
        for frame in range(17):
            root_bytes += struct.pack('<dfff', duration(c)*frame/16,
                                      *(scalar_key(c, frame, 0, k) for k in range(3)))
        assert (key, d, looping, reserved) == (c, duration(c), int(c != 3), 0)
        assert pose_hash == fnv(raws[c-1]) and root_hash == fnv(root_bytes)
    assert struct.unpack_from('<3I', raw, at) == (0, 1, 2)
    at += 12
    assert struct.unpack_from('<f', raw, at) == (.25,)
    at += 4
    weights_raw = raw[at:at+dimensions*4]
    weights = struct.unpack('<21f', weights_raw)
    assert weights == (1.,)*21
    at += dimensions*4
    record_bytes = raw[at:]
    table, identities = [], []
    for _ in range(count):
        c, time, tags = struct.unpack_from('<QfQ', raw, at)
        at += 20
        values = list(struct.unpack_from('<21f', raw, at))
        at += dimensions*4
        expected = pack_features(points_at(c, time, neutral), points_at(c, time-step, neutral),
                                 step, displacement(c, time, time+.25 if c != 3 else min(.5, time+.25)))
        near(values, expected, ('baked hierarchical feature basis/velocity/horizon', neutral, c, time))
        assert tags == 1 << (c-1)
        table.append((c, time, tags, values))
        identities.append((c, time))
    assert at == len(raw) and identities == sorted(set(identities))
    assert [sum(c == row[0] for row in table) for c in [1, 2, 3]] == [16, 16, 17]
    canonical = struct.pack('<III', 1, schema, dimensions)+weights_raw+struct.pack('<I', count)+record_bytes
    assert fnv(canonical) == fingerprint
    return table, fingerprint, weights
table, fingerprint, weights = packet(setup['packet'], True)
legacy_table, legacy_fingerprint, _ = packet(setup['legacy'], False)
assert any(a[3] != b[3] for a, b in zip(table, legacy_table))

def rotation_at(c, time):
    frame = min(16., time/duration(c)*16)
    left = int(frame)
    right = min(16, left+1)
    return interpolate(matrix(qkey(c, left, 0)), matrix(qkey(c, right, 0)), frame-left)
def interval(c, begin, end):
    if begin == end:
        return identity
    d = duration(c)
    loops = 0 if c == 3 else math.floor(end/d)-math.floor(begin/d)
    b = begin if c == 3 else begin % d
    e = end if c == 3 else end % d
    origin_inverse = inverse(rotation_at(c, 0))
    start = mul(origin_inverse, rotation_at(c, b))
    finish = mul(origin_inverse, rotation_at(c, e))
    cycle = mul(origin_inverse, rotation_at(c, d))
    return mul(mul(inverse(start), power(cycle, loops)), finish)
def cost(values, reference):
    total = 0.
    for w, x, y in zip(weights, values, reference):
        delta = float(x)-y
        total += w*delta*delta
    return total
def nearest(c, clock):
    def distance(row):
        delta = abs(row[1]-clock)
        return (min(delta, duration(c)-delta) if c != 3 else delta, row[1])
    return min((row for row in table if row[0] == c), key=distance)
def events_at(c, begin, end):
    d = duration(c)
    keys = [(0., c*10, 100+c), (.25*d, c*10+1, 200+c),
            (d if c == 3 else .75*d, c*10+2, 300+c)]
    events = []
    for cycle in range(1 if c == 3 else int(end/d)+1):
        for time, key, payload in keys:
            occurrence = cycle*d+time
            if begin < occurrence <= end:
                events.append([key, payload, time, occurrence-begin, cycle])
    return sorted(events, key=lambda e: e[3])
def affine_product(a, b):
    return [sum(a[k*4+i]*b[j*4+k] for k in range(4)) for j in range(4) for i in range(4)]
def local_trs(position, axis, angle, scale):
    q = [0., 0., 0., f32(math.cos(angle/2))]
    q[axis] = f32(math.sin(angle/2))
    return [*position, *unit(q), *scale]
def column_trs(pose):
    rotation = matrix(pose[3:7])
    result = [0.]*16
    for i in range(3):
        for j in range(3):
            result[j*4+i] = rotation[i][j]*pose[7+j]
        result[12+i] = pose[i]
    result[15] = 1.
    return result
child_local = local_trs([.25, .5, -.75], 2, .3, [.5, 1.5, 2.])
sentinel_local = local_trs([7., 8., 9.], 1, .4, [1.25, 2.5, -.75])
child_matrix = column_trs(child_local)
inverse_bind = [identity4.copy() for _ in range(3)]
inverse_bind[1][7] = -1.
inverse_bind[2][3], inverse_bind[2][7], inverse_bind[2][11] = f32(-.4), -1.25, f32(.2)
counts = dict(switch=0, loop=0, endpoint=0, hold=0, zero=0, events=0, noncommuting=0, observations=0)
for n, (initial, first, yaw) in enumerate(scenarios):
    selected = rows[n*11:n*11+11]
    clip, clock, feature_time, continuation_cost = None, 0., 0., 0.
    orientation, position, previous_q = matrix(initial), [0., 0., 0.], initial
    animation_tick, observation_tick, visible_seconds = 0, 0, 0.
    visible_points, previous_points = points_at(1, 0), None
    for step, row in enumerate(selected):
        wanted = 1 if step <= 2 or step == 10 else 2 if step <= 5 else 3
        seconds = (first if step == 1 else 1.25-first if step == 2 else .125 if step == 3
                   else .25 if step in [4, 7, 9, 10] else .5 if step in [5, 8] else 0.)
        ready, switched = step != 5, False
        desired = [f32(.15+.25*math.sin(n*.013+step*.2)), 0.,
                   f32(.05*math.cos(n*.017+step*.3))]
        delta, motion, events = identity, [0., 0., 0.], []
        if ready:
            expected_features = pack_features(visible_points,
                visible_points if visible_seconds == 0 else previous_points,
                .125 if visible_seconds == 0 else visible_seconds, desired)
            assert isinstance(row['observation'], list) and len(row['observation']) == 21
            near(row['observation'], expected_features, ('actual preceding visible pose observation', n, step))
            # Exact scalar search uses independently decoded f32 table/query inputs after checking
            # their matrix/finite-difference meaning. It never uses a native selection/cost oracle.
            query_values = row['observation']
            eligible = [item for item in table if item[2] & (1 << (wanted-1))]
            best = min(eligible, key=lambda item: (cost(query_values, item[3]), item[0], item[1]))
            anchor = nearest(clip, clock) if clip is not None else None
            switched = clip is None or anchor[2] & (1 << (wanted-1)) == 0
            # All scenarios are <60s: eligible continuation is retained by the configured hold.
            if switched:
                clip, clock = best[:2]
                anchor = nearest(clip, clock)
                continuation_cost = cost(query_values, best[3])
                counts['switch'] += 1
            else:
                continuation_cost = cost(query_values, anchor[3])
            feature_time = anchor[1]
            previous_points = visible_points
            observation_tick = step+1
            counts['observations'] += 1
            end = clock+seconds if clip != 3 else min(.5, clock+seconds)
            delta = interval(clip, clock, end)
            counts['noncommuting'] += int(max(abs(a-b) for ar, br in
                zip(mul(orientation, delta), mul(delta, orientation))
                for a, b in zip(ar, br)) > 1e-4)
            orientation = mul(orientation, delta)
            motion = displacement(clip, clock, end)
            if seconds > 0:
                position[0] += math.cos(yaw)*motion[0]+math.sin(yaw)*motion[2]
                position[1] += motion[1]
                position[2] += -math.sin(yaw)*motion[0]+math.cos(yaw)*motion[2]+.2*seconds
            events = events_at(clip, clock, end)
            counts['events'] += len(events)
            counts['loop'] += int(clip != 3 and end >= duration(clip))
            clock = phase(clip, end)
            visible_points = points_at(clip, clock)
            visible_seconds = seconds
            animation_tick = step+1
        else:
            assert row['observation'] is None
        assert row['id'] == n and row['phase'] == step and row['tick'] == step+1
        assert row['animation_tick'] == animation_tick and row['observation_tick'] == observation_tick
        assert row['fingerprint'] == fingerprint
        assert row['clip'] == clip and abs(row['clock']-clock) < 1e-12
        assert row['feature_time'] == feature_time
        assert abs(row['cost']-continuation_cost) < 1e-10*max(1., continuation_cost)
        assert row['searched'] == int(ready) and row['switched'] == int(switched) and row['hold'] == int(not ready)
        near_rotation(matrix(row['root_delta']), delta, ('selected local-right interval', n, step))
        near_rotation(matrix(row['orientation']), orientation, ('single actual orientation consumption', n, step))
        assert abs(sum(v*v for v in row['orientation'])-1) < 2e-6 and row['root_joint'] == [0, 0, 0, 1]
        near(row['clip_delta'], motion, ('independent root translation', n, step))
        near(row['position'], position, ('actual motor/yaw/external velocity', n, step))
        matrices = globals_at(clip, clock)
        assert len(row['palettes']) == 3 and row['palettes'][0] == identity4
        for joint in range(3):
            near(row['palettes'][joint], matrix4product(matrices[joint], inverse_bind[joint]),
                 ('all root-child-tip palette entries', n, step, joint))
        assert len(row['events']) == len(events)
        for actual, expected in zip(row['events'], events):
            assert actual[:2] == expected[:2] and actual[4] == expected[4]
            near(actual[2:4], expected[2:4], ('event time', n, step), 1e-12)
        expected_world = [0.]*16
        for i in range(3):
            for j in range(3):
                expected_world[j*4+i] = orientation[i][j]*[2, 3, -4][j]
            expected_world[12+i] = position[i]
        expected_world[15] = 1.
        near(row['world_matrix'], expected_world, ('actual observed World transaction', n, step), 2e-4)
        near(row['child_world'], affine_product(expected_world, child_matrix), ('descendant affine including shear', n, step), 2e-4)
        near(row['child_local'], child_local, ('child local TRS retained', n, step), 1e-12)
        near(row['sentinel'], sentinel_local, ('sibling TRS retained', n, step), 1e-12)
        assert row['hierarchy'] == [1, 1, 1] and row['sentinel_components'] == [1, 78, 9]
        assert row['child_light'] == 2.5 and row['scene_active'] == 1
        if not ready or seconds == 0 or step == 9:
            assert row['orientation'] == previous_q and row['root_delta'] == [0, 0, 0, 1]
            counts['hold' if not ready else 'endpoint' if step == 9 else 'zero'] += 1
        previous_q = row['orientation']
assert counts['switch'] == 4096 and counts['observations'] == 10240 and all(counts.values()), counts
print('ORIENTED_OBSERVATION_PROCESS separate_process=1 vectors1024=1 observations11264=1 '
      'raw_nps1=1 packet_v2=1 legacy_v1=1 packet_crc=1 table_fnv=1 source_fnv=1 '
      'hierarchical_features=1 root_neutral=1 finite_difference=1 previous_visible=1 scalar_search=1 '
      'matrix_oracle=1 noncommuting=1 selected_interval=1 loop=1 clamp=1 endpoint_once=1 '
      'forced_switch=1 no_prefix=1 zero=1 hold_clock=1 held_query=1 events=1 actual_motor=1 '
      'explicit_yaw=1 external_velocity=1 full_palette=1 root_stripped=1 world_transaction=1 '
      'scale_preserved=1 child_affine=1 child_local=1 hierarchy=1 sentinel=1 scene_lifecycle=1')
