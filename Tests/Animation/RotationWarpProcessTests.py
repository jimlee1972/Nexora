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
rng=random.Random(0x57525052);inputs=[];scenarios=[]
def quaternion():
    axis=unit([rng.uniform(-1,1),rng.uniform(-1,1),rng.uniform(-1,1),0])[:3];angle=rng.uniform(-1.2,1.2)
    scale=rng.choice([-3.,.5,1.,7.]);return [f32(v*scale) for v in [*(v*math.sin(angle/2) for v in axis),math.cos(angle/2)]]
for n in range(1024):
    mode='P' if n%3==0 else 'A';count=1 if n%31==0 and mode=='P' else 2+n%4;duration=1.
    keys=[(k/max(1,count-1),quaternion()) for k in range(count)]
    wb=.125+(n%3)/8;we=wb+.25+(n%5)*.25;loop=0 if n%23==0 else 1
    start=quaternion();target=quaternion();begin=rng.randrange(1024)/2048;end=begin+rng.randrange(8192)/2048
    if n%7==0:begin,end=wb,we
    if n%11==0:begin=end=.5
    if n%13==0:begin=-.125
    if n%17==0:end=1000001.
    if n%19==0:begin=we+.25;end=begin+.125
    if n%29==0:wb=-.25
    if n%37==0:we=wb
    if n%43==0:target=[0.,0.,0.,0.]
    if n%41==0 and mode=='A':
        keys=[(0.,[0.,0.,0.,1.]),(1.,[0.,0.,0.,1.])];count=2;wb=0.;we=1000000.;loop=1
        start=[0.,0.,0.,1.];target=[1.,0.,0.,0.];begin=0.;end=1000000. if n%82==0 else 500000.
    fields=[mode,str(count),repr(duration),repr(wb),repr(we),str(loop),*(repr(v) for v in start),*(repr(v) for v in target),repr(begin),repr(end)]
    for time,q in keys:fields += [repr(time),*(repr(v) for v in q)]
    inputs.append(' '.join(fields));scenarios.append((mode,count,duration,wb,we,loop,start,target,begin,end,keys))
process=subprocess.run([args.exe,'--wire'],input='\n'.join(inputs)+'\n',capture_output=True,text=True,timeout=35,check=False)
assert process.returncode==0,process.stderr
assert len(process.stdout)<8*1024*1024
rows=[json.loads(line) for line in process.stdout.splitlines()];assert len(rows)==len(scenarios)==1024
counts=dict(compressed=0,authored=0,refused=0,bind_refused=0,target=0,outside=0,large=0)
def near(actual,expected,identity):
    error=max(abs(actual[i][j]-expected[i][j]) for i in range(3) for j in range(3))
    assert error<5e-5,('independent left-correction path matrix',identity,error)
for n,(row,scenario) in enumerate(zip(rows,scenarios)):
    mode,count,duration,wb,we,loop,start,target,begin,end,keys=scenario
    assert row['source']
    if mode=='P':
        raw=bytes.fromhex(row['nps1']);assert struct.unpack_from('<4I',raw)==(0x3153504e,1,2,count)
        assert len(raw)==16+2*48+count*2*20
        keys=[(k/max(1,count-1),[f32(v/32767) for v in struct.unpack_from('<4h',raw,16+2*48+k*2*20+6)]) for k in range(count)]
        if count==1:keys.append((duration,keys[0][1]))
        counts['compressed']+=1
    else:
        assert row['nps1']=='';keys=[(time,canonical(q)) for time,q in keys]
        assert row['source']==fnv(struct.pack('<IdI',1,duration,count)+b''.join(struct.pack('<d4f',time,*q) for time,q in keys)),('source fingerprint',n)
        counts['authored']+=1
    def base(time):
        cycles=math.floor(time/duration) if loop else 0;phase=time-cycles*duration
        zero=sample(keys,0);cycle=mul(inverse(zero),sample(keys,duration));relative=mul(inverse(zero),sample(keys,phase))
        return mul(power(cycle,cycles),relative)
    valid_times=0<=begin<=end<=duration*(1000000 if loop else 1)
    if valid_times:
        assert row['authored'] is not None
        near(matrix(row['authored']),mul(inverse(base(begin)),base(end)),('authored',n))
    else:assert row['authored'] is None
    bound=0<=wb<we<=duration*(1000000 if loop else 1) and math.hypot(*start)>1e-12 and math.hypot(*target)>1e-12
    assert row['bound']==int(bound) and row['window']==([wb,we] if bound else [0,0]) and row['frozen']==(row['source'] if bound else 0),('binding identity',n)
    if not bound:counts['bind_refused']+=1
    if not bound or not valid_times:
        assert row['delta'] is None;counts['refused']+=1;continue
    q=row['delta'];assert q and all(math.isfinite(v) for v in q) and abs(sum(v*v for v in q)-1)<2e-6
    assert next(v for v in q[::-1] if v)>0
    correction=mul(mul(mul(base(wb),inverse(matrix(start))),matrix(target)),inverse(base(we)))
    def path(time):
        u=max(0.,min(1.,(time-wb)/(we-wb)));weight=u*u*(3-2*u)
        return mul(fractional(correction,weight),base(time))
    expected=identity if begin==end else mul(inverse(path(begin)),path(end));near(matrix(q),expected,n)
    if end<=wb or begin>=we:
        assert row['delta']==row['authored'],('exact outside-window increment',n);counts['outside']+=1
    if begin==wb and end==we:
        near(mul(matrix(start),matrix(q)),matrix(target),('world target',n));counts['target']+=1
    if end>=1000000:counts['large']+=1
assert all(counts.values()),counts
print('ANIMATION_ROTATION_WARP_PROCESS separate_process=1 vectors1024=1 matrix_oracle=1 left_correction=1 noncommuting=1 target=1 exact_outside=1 compressed_nps1=1 source_fingerprint=1 binding_identity=1 shortest=1 max_cycles=1 noalloc_sample=1 refusals=1')
