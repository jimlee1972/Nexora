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


rng=random.Random(0x574f524c);inputs=[];scenarios=[]
for n in range(1024):
    axis=unit([rng.uniform(-1,1),rng.uniform(-1,1),rng.uniform(-1,1),0])[:3]
    angle=rng.uniform(-1.5,1.5);q=list(map(f32,[*(v*math.sin(angle/2) for v in axis),math.cos(angle/2)]))
    first=rng.choice([.625,.75,.875]);second=1.25-first+rng.choice([0.,.125,.25]);yaw=rng.uniform(-2,2)
    scenarios.append((q,first,second,yaw));inputs.append(' '.join(map(str,[n,*q,first,second,yaw])))
result=subprocess.run([args.exe,'wire'],input='\n'.join(inputs)+'\n',capture_output=True,text=True,timeout=60,check=False)
assert result.returncode==0,result.stderr
assert len(result.stdout)<32*1024*1024
rows=[json.loads(line) for line in result.stdout.splitlines()];assert len(rows)==10240
identity4=[float(i==j) for i in range(4) for j in range(4)]
def mat4product(a,b):return [sum(a[i*4+k]*b[k*4+j] for k in range(4)) for i in range(4) for j in range(4)]
def near_matrix(a,b,what):assert max(abs(a[i][j]-b[i][j]) for i in range(3) for j in range(3))<6e-5,what
def axis_matrix(axis,angle):
    q=[0.,0.,0.,f32(math.cos(angle/2))];q[axis]=f32(math.sin(angle/2));return matrix(q)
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
raw_reference=None;counts=dict(priority=0,exit=0,marker=0,losing=0,completion=0,hold=0,zero=0,events=0)
for n,(initial,first,second,yaw) in enumerate(scenarios):
    selected=rows[n*10:n*10+10];raws=[bytes.fromhex(x) for x in selected[0]['raw']]
    assert len(raws)==3 and all(struct.unpack_from('<4I',raw)==(0x3153504e,1,2,17) and len(raw)==792 for raw in raws)
    if raw_reference is None:raw_reference=raws
    assert raws==raw_reference
    def scalar_key(c,frame,joint,channel):
        raw=raws[c-1];low=struct.unpack_from('<f',raw,16+joint*48+channel*4)[0];high=struct.unpack_from('<f',raw,16+joint*48+(channel+6)*4)[0]
        offset=channel*2 if channel<3 else 14+(channel-3)*2
        fraction=struct.unpack_from('<H',raw,16+2*48+(frame*2+joint)*20+offset)[0]/65535
        return f32(low+(high-low)*fraction)
    def qkey(c,frame,joint):return [f32(v/32767) for v in struct.unpack_from('<4h',raws[c-1],16+2*48+(frame*2+joint)*20+6)]
    def duration(c):return .5 if c==3 else 1.
    def phase(c,time):return min(duration(c),time) if c==3 else time%duration(c)
    def rotation_path(c,time):
        if c==3:
            keys=[(0,axis_matrix(2,.3)),(.25,axis_matrix(0,.9)),(.5,axis_matrix(1,1.1))]
            at=0 if time<=.25 else 1;a,b=keys[at],keys[at+1]
            return interpolate(a[1],b[1],(time-a[0])/(b[0]-a[0]))
        cycle=math.floor(time);f=(time-cycle)*16;left=int(f);right=min(16,left+1)
        q0=matrix(qkey(c,0,0));end=matrix(qkey(c,16,0));current=interpolate(matrix(qkey(c,left,0)),matrix(qkey(c,right,0)),f-left)
        return mul(mul(mul(q0,power(mul(inverse(q0),end),cycle)),inverse(q0)),current)
    def translation_path(c,time):
        d=duration(c);cycle=0 if c==3 else math.floor(time/d);f=(time-cycle*d)/d*16;left=min(16,int(f));right=min(16,left+1)
        return cycle*(scalar_key(c,16,0,0)-scalar_key(c,0,0,0))+scalar_key(c,left,0,0)+(scalar_key(c,right,0,0)-scalar_key(c,left,0,0))*(f-left)
    def child_palette(c,time):
        f=phase(c,time)/duration(c)*16;left=min(16,int(f));right=min(16,left+1);t=f-left
        values=[f32(scalar_key(c,left,1,k)+(scalar_key(c,right,1,k)-scalar_key(c,left,1,k))*t) for k in range(6)]
        a,b=qkey(c,left,1),qkey(c,right,1)
        if sum(x*y for x,y in zip(a,b))<0:b=[-v for v in b]
        rotation=matrix([x+(y-x)*t for x,y in zip(a,b)])
        local=[0.]*16
        for i in range(3):
            for j in range(3):local[i*4+j]=rotation[i][j]*values[3+j]
            local[i*4+3]=values[i]
        local[15]=1.;inv=identity4.copy();inv[7]=-1.;return mat4product(local,inv)
    def event_reference(c,begin,end):
        d=duration(c);keys=[(0,c*10,100+c),(d*.25,c*10+1,200+c),(d*(1 if c==3 else .75),c*10+2,300+c)]
        events=[]
        for cycle in range(1 if c==3 else int(end/d)+1):
            for time,identity,payload in keys:
                occurrence=cycle*d+time
                if begin<occurrence<=end:events.append([identity,payload,time,occurrence-begin,cycle])
        return sorted(events,key=lambda x:x[3])

    state=10;clock=0.;residency=0.;cycles=0;visible=False;completed=False
    pending={11:True,12:True,13:False};integer=9007199254740993
    world=matrix(initial);position=[0.,0.,0.];previous_q=initial
    for step,row in enumerate(selected):
        if step==5:pending[12]=False;pending[13]=True
        seconds=first if step==1 else second if step==2 else .5 if step in [3,7] else .125 if step in [5,6] else .25 if step==9 else 0.
        ready=step!=3;edge=None;incoming=state//10
        # Separate scalar graph model: priority, minimum residency and prior accepted clip exit.
        exit_reached=cycles>1 or (cycles==1 and clock>=.25)
        eligible=[]
        if ready and visible:
            if state==10 and residency>=1 and exit_reached and pending[11] and integer==9007199254740993:eligible.append((10,100,20,11))
            if state!=30 and residency>=1 and exit_reached and pending[12]:eligible.append((9,101,30,12))
            if state==20 and residency>=.125 and pending[13]:eligible.append((0,110,30,13))
            if state==30 and completed:eligible.append((0,120,10,None))
        if eligible:
            chosen=sorted(eligible,key=lambda x:(-x[0],x[1]))[0];_,edge,destination,trigger=chosen
            if len(eligible)>1:counts['priority']+=1
            entry={10:0.,20:.375,30:.125}[destination]
            if edge==100:
                # Common L/R marker segments map the outgoing interval fraction into the target.
                left=0. if clock<.5 else .5;right=left+.5
                entry=left+(clock-left)/(right-left)*.5;counts['marker']+=1;counts['exit']+=1
            state=destination;incoming=state//10;clock=entry;cycles=0;residency=0.;completed=False
            if trigger is not None:pending[trigger]=False
            if edge==100:assert pending[12];counts['losing']+=1
            if edge==120:counts['completion']+=1
        delta=identity;motion=[0.,0.,0.];events=[]
        if ready:
            end=clock+seconds if incoming!=3 else min(.5,clock+seconds)
            if seconds and end>clock:
                delta=mul(inverse(rotation_path(incoming,clock)),rotation_path(incoming,end));world=mul(world,delta)
            displacement=translation_path(incoming,end)-translation_path(incoming,clock)
            motion=[math.cos(yaw)*displacement,0.,-math.sin(yaw)*displacement]
            position=[x+y for x,y in zip(position,motion)]
            events=event_reference(incoming,clock,end);counts['events']+=len(events)
            if incoming!=3:cycles=min(1025,cycles+math.floor(end/duration(incoming)))
            clock=phase(incoming,end);residency+=seconds
            completed=incoming==3 and clock==.5
        visible=True
        assert row['id']==n and row['phase']==step and row['tick']==step+1
        assert row['state']==state and row['transition']==(edge or 0) and row['state_seconds']==residency
        assert row['clip']==incoming and row['clock']==clock and row['hold']==int(not ready) and row['completed']==int(completed)
        assert row['pending']==[int(pending[k]) for k in [11,12,13]]
        assert (step==0 and len(row['raw'])==3) or (step!=0 and row['raw']==[])
        near_matrix(matrix(row['orientation']),world,('typed selected incoming rotation',n,step))
        near_matrix(matrix(row['root_delta']),delta,('single graph-consumed interval',n,step))
        assert abs(sum(v*v for v in row['orientation'])-1)<2e-6
        assert row['root_joint']==[0,0,0,1] and row['root_palette']==identity4
        assert max(abs(x-y) for x,y in zip(row['root_motion'],motion))<4e-5,('graph explicit yaw interval',n,step)
        assert max(abs(x-y) for x,y in zip(row['position'],position))<5e-5,('graph actual motor position',n,step)
        palette=child_palette(incoming,clock)
        assert max(abs(x-y) for x,y in zip(row['child_palette'],palette))<6e-5,('full graph child CPU palette',n,step)
        assert len(row['events'])==len(events)
        for actual,event in zip(row['events'],events):
            assert actual[:2]==event[:2] and actual[4]==event[4]
            assert abs(actual[2]-event[2])<1e-12 and abs(actual[3]-event[3])<1e-12
        expected_world=[0.]*16
        for i in range(3):
            for j in range(3):expected_world[j*4+i]=world[i][j]*[2,3,-4][j]
            expected_world[12+i]=position[i]
        expected_world[15]=1.
        assert max(abs(x-y) for x,y in zip(row['world_matrix'],expected_world))<2e-4,('full actual graph scaled World',n,step)
        assert row['scene_active']==1 and row['sentinel_components']==[1,78,9]
        assert len(row['child_local'])==len(row['sentinel'])==10
        assert max(abs(x-y) for x,y in zip(row['child_local'],child_local))<1e-12,('child local TRS retained',n,step)
        assert max(abs(x-y) for x,y in zip(row['sentinel'],sentinel_local))<1e-12,('sibling TRS retained',n,step)
        expected_child=affine_product(expected_world,child_matrix)
        assert max(abs(x-y) for x,y in zip(row['child_world'],expected_child))<2e-4,('full descendant affine including shear',n,step)
        if step in [0,3,4,8]:
            assert row['orientation']==previous_q and row['root_delta']==[0,0,0,1]
            counts['hold' if step==3 else 'zero']+=1
        previous_q=row['orientation']
assert all(counts.values()),counts
print('STATE_WORLD_PROCESS separate_process=1 vectors1024=1 observations10240=1 graph_oracle=1 typed_int64=1 priority=1 normalized_exit=1 minimum_residency=1 marker_entry=1 trigger_latches=1 losing_trigger=1 completion=1 matrix_oracle=1 raw_nps1=1 noncommuting=1 selected_interval=1 loop=1 hold_clock=1 zero_transition=1 events=1 consumed_translation=1 explicit_yaw=1 actual_motor=1 root_stripped=1 full_palette=1 world_publication=1 scale_preserved=1 child_affine=1 child_local=1 sentinel=1 scene_lifecycle=1 root_publication=1')
