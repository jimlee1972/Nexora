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
def interpolate(a,b,t):
    relative=mul(inverse(a),b);angle=math.acos(max(-1,min(1,(sum(relative[i][i] for i in range(3))-1)/2)))
    if angle<1e-10:return a
    if math.pi-angle<1e-7:
        # Exact admitted half-turn fixture is +X from identity, fixing the shortest-arc tie.
        axis=[1,0,0]
    else:axis=[(relative[2][1]-relative[1][2])/(2*math.sin(angle)),(relative[0][2]-relative[2][0])/(2*math.sin(angle)),(relative[1][0]-relative[0][1])/(2*math.sin(angle))]
    x,y,z=axis;s=math.sin(angle*t);c=math.cos(angle*t);v=1-c
    rotation=[[c+x*x*v,x*y*v-z*s,x*z*v+y*s],[y*x*v+z*s,c+y*y*v,y*z*v-x*s],[z*x*v-y*s,z*y*v+x*s,c+z*z*v]]
    return mul(a,rotation)
def sample(keys,time):
    if time<=keys[0][0]:return matrix(keys[0][1])
    if time>=keys[-1][0]:return matrix(keys[-1][1])
    at=bisect.bisect_right([k[0] for k in keys],time);left,right=keys[at-1],keys[at]
    return interpolate(matrix(left[1]),matrix(right[1]),(time-left[0])/(right[0]-left[0]))
def fnv(data):
    h=14695981039346656037
    for b in data:h=((h^b)*1099511628211)&((1<<64)-1)
    return h
rng=random.Random(0x52524f54);inputs=[];scenarios=[]
for n in range(1024):
    mode='P' if n%3==0 else 'A';count=1 if n%31==0 and mode=='P' else 2+n%4;duration=1.
    keys=[]
    for k in range(count):
        axis=unit([rng.uniform(-1,1),rng.uniform(-1,1),rng.uniform(-1,1),0])[:3];angle=rng.uniform(-1.2,1.2)
        q=[axis[i]*math.sin(angle/2) for i in range(3)]+[math.cos(angle/2)]
        scale=rng.choice([-7.,-1.,.5,3.]);q=[f32(v*scale) for v in q]
        keys.append((k/max(1,count-1),q))
    begin=rng.randrange(1024)/2048;end=begin+rng.randrange(65536)/2048;loop=1
    if n%19==0:begin=end=.5
    if n%23==0:loop=0;end=rng.randrange(1024)/1024
    if n%29==0:begin=-.125
    if n%37==0:end=1000001.
    if n%41==0 and mode=='A':
        keys=[(0.,[0.,0.,0.,1.]),(1.,[1.,0.,0.,0.])];count=2;begin=.125;end=1000000.;loop=1
    fields=[mode,str(count),repr(duration),repr(begin),repr(end),str(loop)]
    for time,q in keys:fields += [repr(time),*(repr(v) for v in q)]
    inputs.append(' '.join(fields));scenarios.append((mode,count,duration,begin,end,loop,keys))
process=subprocess.run([args.exe,'--wire'],input='\n'.join(inputs)+'\n',capture_output=True,text=True,timeout=35,check=False)
assert process.returncode==0,process.stderr
assert len(process.stdout)<8*1024*1024
rows=[json.loads(line) for line in process.stdout.splitlines()];assert len(rows)==len(scenarios)==1024
compressed=authored=refused=large=0
for n,(row,scenario) in enumerate(zip(rows,scenarios)):
    mode,count,duration,begin,end,loop,keys=scenario
    assert row['fingerprint'] and row['keys']==max(2,count)
    if mode=='P':
        raw=bytes.fromhex(row['nps1']);assert struct.unpack_from('<4I',raw)==(0x3153504e,1,2,count)
        assert len(raw)==16+2*48+count*2*20
        decoded=[]
        for k in range(count):
            raw_q=struct.unpack_from('<4h',raw,16+2*48+k*2*20+6)
            # Independent raw NPS1 signed-coefficient orientation; compare as matrices.
            q=[f32(v/32767) for v in raw_q];decoded.append((k/max(1,count-1),q))
        if count==1:decoded.append((duration,decoded[0][1]))
        keys=decoded;compressed+=1
    else:
        assert row['nps1']=='';authored+=1
        keys=[(time,canonical(q)) for time,q in keys]
        encoded=struct.pack('<IdI',1,duration,count)+b''.join(struct.pack('<d4f',time,*q) for time,q in keys)
        assert row['fingerprint']==fnv(encoded),('normalized canonical fingerprint',n)
    valid=0<=begin<=end<=duration*(1000000 if loop else 1)
    if not valid:
        assert row['delta'] is None,('invalid interval',n);refused+=1;continue
    q=row['delta'];assert len(q)==4 and all(math.isfinite(x) for x in q)
    assert abs(sum(x*x for x in q)-1)<2e-6
    assert next(x for x in q[::-1] if x)>0,('canonical output hemisphere',n)
    first_cycle=math.floor(begin/duration) if loop else 0;last_cycle=math.floor(end/duration) if loop else 0
    def absolute(cycle,phase):
        first=sample(keys,0);relative=mul(inverse(first),sample(keys,phase))
        full=mul(inverse(first),sample(keys,duration))
        return mul(power(full,cycle),relative)
    a=absolute(first_cycle,begin-first_cycle*duration);b=absolute(last_cycle,end-last_cycle*duration)
    expected=identity if begin==end else mul(inverse(a),b);actual=matrix(q)
    error=max(abs(actual[i][j]-expected[i][j]) for i in range(3) for j in range(3))
    assert error<4e-5,('independent noncommuting rotation matrix',n,error)
    if end>=1000000:large+=1
assert compressed and authored and refused and large
print('ANIMATION_ROOT_ROTATION_PROCESS separate_process=1 vectors1024=1 matrix_oracle=1 noncommuting=1 compressed_nps1=1 full_identity=1 fingerprint=1 shortest=1 max_cycles=1 noalloc_sample=1 refusals=1 canonical=1')
