"""Independent rotation-matrix interval oracle over a manually built native producer."""
import argparse,bisect,json,math,random,struct,subprocess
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
random_source = random.Random(0x4D4D5254)
inputs, scenarios = [], []
for n in range(1024):
    q = list(map(f32, unit([random_source.uniform(-1, 1) for _ in range(4)])))
    first = random_source.uniform(.25, .75)
    yaw = random_source.uniform(-2, 2)
    scenarios.append((q, first, yaw))
    inputs.append(' '.join(map(str, [n, *q, first, yaw])))
result = subprocess.run([args.exe, 'wire'], input='\n'.join(inputs)+'\n',
                        capture_output=True, text=True, timeout=90, check=False)
assert result.returncode == 0, result.stderr
assert len(result.stdout) < 32*1024*1024
rows = [json.loads(line) for line in result.stdout.splitlines()]
assert len(rows) == 11264
identity4 = [float(i == j) for i in range(4) for j in range(4)]
def near(a, b, what, tolerance=6e-5):
    assert len(a) == len(b) and max(abs(x-y) for x, y in zip(a, b)) < tolerance, what
def near_rotation(a, b, what):
    near([v for row in a for v in row], [v for row in b for v in row], what)
def mat4product(a, b):
    return [sum(a[i*4+k]*b[k*4+j] for k in range(4)) for i in range(4) for j in range(4)]

def local_pose(position,axis,angle,scale):
    q=[0.,0.,0.,f32(math.cos(angle/2))];q[axis]=f32(math.sin(angle/2));q=unit(q)
    return [*position,*q,*scale]
def trs_matrix(pose):
    r=matrix(pose[3:7]);result=[0.]*16
    for i in range(3):
        for j in range(3):result[j*4+i]=r[i][j]*pose[7+j]
        result[12+i]=pose[i]
    result[15]=1.;return result
def affine_product(a,b):
    # Independent column-major parent/child composition, including mirrored nonuniform shear.
    return [sum(a[k*4+i]*b[j*4+k] for k in range(4)) for j in range(4) for i in range(4)]
child_local=local_pose([.25,.5,-.75],2,.3,[.5,1.5,2.])
sentinel_local=local_pose([7.,8.,9.],1,.4,[1.25,2.5,-.75])
child_matrix=trs_matrix(child_local)

raw_reference = None
counts = dict(switch=0, loop=0, endpoint=0, hold=0, zero=0, events=0, noncommuting=0)
for n, (initial, first, yaw) in enumerate(scenarios):
    selected = rows[n*11:n*11+11]
    raws = [bytes.fromhex(x) for x in selected[0]['raw']]
    assert len(raws) == 3
    assert all(len(raw) == 792 and struct.unpack_from('<4I', raw) == (0x3153504e, 1, 2, 17)
               for raw in raws)
    if raw_reference is None:
        raw_reference = raws
    assert raws == raw_reference
    def scalar_key(c, frame, joint, channel):
        raw = raws[c-1]
        low = struct.unpack_from('<f', raw, 16+joint*48+channel*4)[0]
        high = struct.unpack_from('<f', raw, 16+joint*48+(channel+6)*4)[0]
        offset = channel*2 if channel < 3 else 14+(channel-3)*2
        value = struct.unpack_from('<H', raw, 112+(frame*2+joint)*20+offset)[0]
        return f32(low+(high-low)*(value/65535))
    def qkey(c, frame, joint):
        return [f32(v/32767) for v in struct.unpack_from('<4h', raws[c-1],
                                                        112+(frame*2+joint)*20+6)]
    def duration(c):
        return .5 if c == 3 else 1.
    def phase(c, time):
        return min(.5, time) if c == 3 else time % duration(c)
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
        # Matrices establish the local-right interval, including noncommuting loop transport.
        start = mul(origin_inverse, rotation_at(c, b))
        finish = mul(origin_inverse, rotation_at(c, e))
        cycle = mul(origin_inverse, rotation_at(c, d))
        return mul(mul(inverse(start), power(cycle, loops)), finish)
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
    def child_palette(c, time):
        frame = phase(c, time)/duration(c)*16
        left = int(frame)
        right = min(16, left+1)
        t = frame-left
        values = [f32(scalar_key(c, left, 1, k)+
                      (scalar_key(c, right, 1, k)-scalar_key(c, left, 1, k))*t)
                  for k in range(6)]
        rotation = interpolate(matrix(qkey(c, left, 1)), matrix(qkey(c, right, 1)), t)
        local = [0.]*16
        for i in range(3):
            for j in range(3):
                local[i*4+j] = rotation[i][j]*values[3+j]
            local[i*4+3] = values[i]
        local[15] = 1.
        inv = identity4.copy()
        inv[7] = -1.
        return mat4product(local, inv)
    def event_reference(c, begin, end):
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

    clip, clock = None, 0.
    orientation, position, previous_q = matrix(initial), [0., 0., 0.], initial
    animation_tick = 0
    # Independent finite scalar search: each required tag admits exactly one feature row.
    samples = [(1, .25, 1, 0.), (2, .375, 2, 10.), (3, .125, 4, 20.)]
    feature_time = 0.
    for step, row in enumerate(selected):
        query_id = 1 if step <= 2 or step == 10 else 2 if step <= 5 else 3
        query_tag, query_feature = 1 << (query_id-1), (query_id-1)*10.
        seconds = (first if step == 1 else 1.25-first if step == 2 else .125 if step == 3
                   else .25 if step in [4, 7, 9, 10] else .5 if step in [5, 8] else 0.)
        ready = step != 5
        switched = False
        delta, displacement, events = identity, [0., 0., 0.], []
        before = clock
        if ready:
            eligible = [s for s in samples if s[2] & query_tag == query_tag]
            best = min(eligible, key=lambda s: ((s[3]-query_feature)**2, s[0], s[1]))
            # The retained continuation has zero cost; only an ineligible tag forces a seek.
            switched = clip is None or not any(s[0] == clip for s in eligible)
            if switched:
                clip, clock, _, _ = best
                counts['switch'] += 1
            feature_time = next(s[1] for s in samples if s[0] == clip)
            end = clock+seconds if clip != 3 else min(.5, clock+seconds)
            delta = interval(clip, clock, end)
            counts['noncommuting'] += int(max(abs(a-b) for ar, br in
                zip(mul(orientation, delta), mul(delta, orientation))
                for a, b in zip(ar, br)) > 1e-4)
            orientation = mul(orientation, delta)
            start_position, end_position = translation_path(clip, clock), translation_path(clip, end)
            displacement = [f32(b-a) for a, b in zip(start_position, end_position)]
            if seconds > 0:
                position[0] += math.cos(yaw)*displacement[0]+math.sin(yaw)*displacement[2]
                position[1] += displacement[1]
                position[2] += -math.sin(yaw)*displacement[0]+math.cos(yaw)*displacement[2]+.2*seconds
            events = event_reference(clip, clock, end)
            counts['events'] += len(events)
            counts['loop'] += int(clip != 3 and end >= duration(clip))
            clock = phase(clip, end)
            animation_tick = step+1
        else:
            assert clock == before
        assert row['id'] == n and row['phase'] == step and row['tick'] == step+1
        assert row['animation_tick'] == animation_tick
        assert row['clip'] == clip and abs(row['clock']-clock) < 1e-12
        assert row['feature_time'] == feature_time
        assert row['searched'] == int(ready) and row['switched'] == int(switched)
        assert row['hold'] == int(not ready)
        assert len(row['raw']) == (3 if step == 0 else 0)
        near_rotation(matrix(row['root_delta']), delta, ('selected interval', n, step))
        near_rotation(matrix(row['orientation']), orientation, ('right-consumed once', n, step))
        assert abs(sum(v*v for v in row['orientation'])-1) < 2e-6
        assert row['root_joint'] == [0, 0, 0, 1] and row['root_palette'] == identity4
        near(row['clip_delta'], displacement, ('independent translation', n, step))
        near(row['position'], position, ('actual motor and external velocity', n, step))
        near(row['child_palette'], child_palette(clip, clock), ('full CPU palette', n, step))
        assert len(row['events']) == len(events), ('event interval', n, step)
        for actual, expected in zip(row['events'], events):
            assert actual[:2] == expected[:2] and actual[4] == expected[4]
            near(actual[2:4], expected[2:4], ('event time', n, step), 1e-12)
        expected_world = [0.]*16
        for i in range(3):
            for j in range(3):
                expected_world[j*4+i] = orientation[i][j]*[2, 3, -4][j]
            expected_world[12+i] = position[i]
        expected_world[15] = 1.
        near(row['world_matrix'], expected_world, ('transactional World publication and scale', n, step), 2e-4)
        near(row['child_world'], affine_product(expected_world, child_matrix),
             ('actual child affine including mirrored-scale shear', n, step), 2e-4)
        near(row['child_local'], child_local, ('unchanged child local TRS', n, step), 1e-12)
        near(row['sentinel'], sentinel_local, ('unchanged sibling TRS', n, step), 1e-12)
        assert row['hierarchy'] == [1, 1, 1]
        assert row['sentinel_components'] == [1, 78, 9]
        assert row['child_light'] == 2.5 and row['scene_active'] == 1
        if not ready or seconds == 0 or step == 9:
            assert row['orientation'] == previous_q and row['root_delta'] == [0, 0, 0, 1]
            counts['hold' if not ready else 'endpoint' if step == 9 else 'zero'] += 1
        previous_q = row['orientation']
assert counts['switch'] == 4096 and all(counts.values()), counts
print('MATCHED_WORLD_PROCESS separate_process=1 vectors1024=1 observations11264=1 scalar_search=1 '
      'raw_nps1=1 matrix_oracle=1 noncommuting=1 selected_interval=1 loop=1 clamp=1 endpoint_once=1 '
      'forced_switch=1 no_prefix=1 zero=1 hold_clock=1 events=1 actual_motor=1 explicit_yaw=1 '
      'external_velocity=1 root_stripped=1 full_palette=1 world_publication=1 scale_preserved=1 child_affine=1 child_local=1 hierarchy=1 sentinel=1 scene_lifecycle=1')
