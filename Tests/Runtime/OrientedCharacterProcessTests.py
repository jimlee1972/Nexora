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
def fnv(data):
    h=14695981039346656037
    for b in data:h=((h^b)*1099511628211)&((1<<64)-1)
    return h
rng=random.Random(0x4f524945);inputs=[];scenarios=[]
def quaternion(limit):
    axis=unit([rng.uniform(-1,1),rng.uniform(-1,1),rng.uniform(-1,1),0])[:3];angle=rng.uniform(-limit,limit)
    return list(map(f32,[*(v*math.sin(angle/2) for v in axis),math.cos(angle/2)]))
for n in range(1024):
    start=quaternion(1);target=quaternion(1.5)
    steps=[(rng.choice([0.,.0625,.1,.125,.2,.25,.375]),int(rng.randrange(4)!=0)) for _ in range(3)]
    if n%19==0:steps=[(.25,1),(.25,1),(.5,1)]
    if n%23==0:steps=[(.125,1),(3.,0),(.25,1)]
    inputs.append(' '.join(map(str,[n,*start,*target,*(v for step in steps for v in step)])))
    scenarios.append((start,target,[(0.,1),*steps]))
result=subprocess.run([args.exe,'--wire'],input='\n'.join(inputs)+'\n',capture_output=True,text=True,timeout=45,check=False)
assert result.returncode==0,result.stderr
assert len(result.stdout)<8*1024*1024
rows=[json.loads(line) for line in result.stdout.splitlines()];assert len(rows)==4096
identity4=[float(i==j) for i in range(4) for j in range(4)]
raw_reference=None;counts=dict(held=0,zero=0,ready=0,deadline=0,noncommuting=0)
def mat4product(a,b):return [sum(a[i*4+k]*b[k*4+j] for k in range(4)) for i in range(4) for j in range(4)]
def near_matrix(a,b,what):
    assert max(abs(a[i][j]-b[i][j]) for i in range(3) for j in range(3))<5e-5,what
for n,(start,target,steps) in enumerate(scenarios):
    selected=rows[n*4:n*4+4];raw=bytes.fromhex(selected[0]['nps1']);assert struct.unpack_from('<4I',raw)==(0x3153504e,1,2,17) and len(raw)==792
    if raw_reference is None:raw_reference=raw
    assert raw==raw_reference
    def scalar_key(frame,joint,channel):
        low=struct.unpack_from('<f',raw,16+joint*48+channel*4)[0];high=struct.unpack_from('<f',raw,16+joint*48+(channel+6)*4)[0]
        offset=channel*2 if channel<3 else 14+(channel-3)*2
        fraction=struct.unpack_from('<H',raw,16+2*48+(frame*2+joint)*20+offset)[0]/65535
        return f32(low+(high-low)*fraction)
    def qkey(frame,joint):return [f32(v/32767) for v in struct.unpack_from('<4h',raw,16+2*48+(frame*2+joint)*20+6)]
    def source_rotation(time):
        cycle=math.floor(time);phase=time-cycle;frame=phase*16;left=int(frame);right=min(16,left+1)
        return mul(power(matrix(qkey(16,0)),cycle),interpolate(matrix(qkey(left,0)),matrix(qkey(right,0)),frame-left))
    def source_x(time):
        cycle=math.floor(time);frame=(time-cycle)*16;left=int(frame);right=min(16,left+1)
        return cycle*(scalar_key(16,0,0)-scalar_key(0,0,0))+scalar_key(left,0,0)+(scalar_key(right,0,0)-scalar_key(left,0,0))*(frame-left)-scalar_key(0,0,0)
    def weight(time):
        u=max(0,min(1,time));return u*u*(3-2*u)
    correction=mul(mul(inverse(matrix(start)),matrix(target)),inverse(source_rotation(1)))
    def path(time):return mul(fractional(correction,weight(time)),source_rotation(time))
    def child_palette(time):
        frame=(time-math.floor(time))*16;left=int(frame);right=min(16,left+1);t=frame-left
        values=[f32(scalar_key(left,1,c)+(scalar_key(right,1,c)-scalar_key(left,1,c))*t) for c in range(6)]
        rotation=interpolate(matrix(qkey(left,1)),matrix(qkey(right,1)),t)
        local=[0.]*16
        for i in range(3):
            for j in range(3):local[i*4+j]=rotation[i][j]*values[3+j]
            local[i*4+3]=values[i]
        local[15]=1.;inverse_bind=identity4.copy();inverse_bind[7]=-1.
        return mat4product(local,inverse_bind)
    clock=0.;last_orientation=None
    for phase,(row,(seconds,ready)) in enumerate(zip(selected,steps)):
        assert row['id']==n and row['phase']==phase and row['tick']==phase+1 and row['scale']==[2,3,-4]
        old_clock=clock
        if ready:clock+=seconds
        assert row['clock']==clock and row['hold']==int(not ready)
        if phase:assert row['nps1']==''
        expected_x=source_x(clock)+(2-(scalar_key(16,0,0)-scalar_key(0,0,0)))*weight(clock)
        assert max(abs(v-w) for v,w in zip(row['position'],[expected_x,0.,0.]))<3e-5,('independent root/motor position',n,phase)
        near_matrix(matrix(row['orientation']),mul(matrix(start),path(clock)),('world orientation',n,phase))
        near_matrix(matrix(row['root_delta']),mul(inverse(path(old_clock)),path(clock)),('consumed once interval',n,phase))
        assert row['root_joint']==[0,0,0,1] and row['root_palette']==identity4,('visible root stripped',n,phase)
        world_rotation=mul(matrix(start),path(clock));world_expected=[0.]*16
        for i in range(3):
            for j in range(3):world_expected[j*4+i]=world_rotation[i][j]*[2,3,-4][j]
            world_expected[12+i]=[expected_x,0,0][i]
        world_expected[15]=1
        assert max(abs(a-b) for a,b in zip(row['world_matrix'],world_expected))<1.5e-4,('actual full scaled World matrix',n,phase)
        expected_palette=child_palette(clock)
        assert max(abs(a-b) for a,b in zip(row['child_palette'],expected_palette))<5e-5,('independent full child palette',n,phase)
        assert abs(sum(v*v for v in row['orientation'])-1)<2e-6
        if not ready:
            counts['held']+=1;assert row['orientation']==last_orientation and row['root_delta']==[0,0,0,1]
        if seconds==0:
            counts['zero']+=1;assert row['orientation']==(start if phase==0 else last_orientation)
        if ready and seconds>0:counts['ready']+=1
        if clock==1:
            near_matrix(matrix(row['orientation']),matrix(target),('target deadline',n,phase));counts['deadline']+=1
        last_orientation=row['orientation']
    counts['noncommuting']+=1
assert all(counts.values()),counts
print('ORIENTED_CHARACTER_PROCESS separate_process=1 vectors1024=1 observations4096=1 matrix_oracle=1 actual_motor=1 compressed_nps1=1 root_once=1 root_stripped=1 full_palette=1 noncommuting=1 target=1 hold_clock=1 zero_time=1 world_publication=1 scale_preserved=1')
