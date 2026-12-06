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
def log_matrix(rotation):
    skew=[rotation[2][1]-rotation[1][2],rotation[0][2]-rotation[2][0],rotation[1][0]-rotation[0][1]]
    length=math.hypot(*skew);cosine=max(-1.,min(1.,(sum(rotation[i][i] for i in range(3))-1)/2))
    angle=math.atan2(length/2,cosine)
    if not length and cosine>=0:return [0.,0.,0.]
    if length>1e-9 or cosine>=0:axis=[v/length for v in skew]
    else:
        pivot=max(range(3),key=lambda i:rotation[i][i]);axis=[0.,0.,0.]
        axis[pivot]=math.sqrt(max(0.,(rotation[pivot][pivot]+1)/2))
        for k in range(3):
            if k!=pivot:axis[k]=(rotation[pivot][k]+rotation[k][pivot])/(4*axis[pivot])
        axis=[v/math.hypot(*axis) for v in axis]
        for v in axis[::-1]:
            if abs(v)>1e-12:
                if v<0:axis=[-x for x in axis]
                break
    return [v*angle for v in axis]
def exp_vector(v):
    # Rodrigues over a rotation vector; no quaternion product or production Jacobian is used.
    theta=math.hypot(*v);square=theta*theta
    a=1-square/6+square*square/120 if theta<1e-4 else math.sin(theta)/theta
    b=.5-square/24+square*square/720 if theta<1e-4 else (1-math.cos(theta))/square
    x,y,z=v;skew=[[0.,-z,y],[z,0.,-x],[-y,x,0.]];second=mul(skew,skew)
    return [[float(i==j)+a*skew[i][j]+b*second[i][j] for j in range(3)] for i in range(3)]
def numerical_body_derivative(function,u):
    # Fourth-order matrix derivative is independent of the native closed-form right Jacobian.
    h=1e-4;far_left,left,right,far_right=[function(u+k*h) for k in [-2,-1,1,2]]
    derivative=[[(far_left[i][j]-8*left[i][j]+8*right[i][j]-far_right[i][j])/(12*h) for j in range(3)] for i in range(3)]
    body=mul(inverse(function(u)),derivative)
    return [(body[2][1]-body[1][2])/2,(body[0][2]-body[2][0])/2,(body[1][0]-body[0][1])/2]
rng=random.Random(0x5452464d);inputs=[];scenarios=[]
def quaternion():
    axis=unit([rng.uniform(-1,1),rng.uniform(-1,1),rng.uniform(-1,1),0])[:3];angle=rng.uniform(-1.5,1.5)
    return list(map(f32,[*(v*math.sin(angle/2) for v in axis),math.cos(angle/2)]))
for n in range(1024):
    goals=[quaternion() for _ in range(4)]
    first=rng.choice([.125,.25,.375]);second=rng.choice([.0625,.125,.25])
    positions=[[rng.uniform(1.5,3),0.,rng.uniform(-.75,.75)] for _ in range(2)]
    inputs.append(' '.join(map(str,[n,*(v for q in goals for v in q),first,second,*(v for p in positions for v in p)])))
    scenarios.append((goals,first,second,positions))
result=subprocess.run([args.exe,'--wire'],input='\n'.join(inputs)+'\n',capture_output=True,text=True,timeout=45,check=False)
assert result.returncode==0,result.stderr
assert len(result.stdout)<16*1024*1024
rows=[json.loads(line) for line in result.stdout.splitlines()];assert len(rows)==7168
identity4=[float(i==j) for i in range(4) for j in range(4)]
def mat4product(a,b):return [sum(a[i*4+k]*b[k*4+j] for k in range(4)) for i in range(4) for j in range(4)]
def near_matrix(a,b,what):
    assert max(abs(a[i][j]-b[i][j]) for i in range(3) for j in range(3))<5e-5,what
raw_reference=None;counts=dict(retarget=0,hold=0,zero=0,deadline=0,post=0)
for n,(goals,first,second,positions) in enumerate(scenarios):
    selected=rows[n*7:n*7+7];raw=bytes.fromhex(selected[0]['nps1'])
    assert struct.unpack_from('<4I',raw)==(0x3153504e,1,2,17) and len(raw)==792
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
    begin=0.;anchor=matrix(goals[0]);clock=0.;tangent=[0.,0.,0.]
    target_log=log_matrix(mul(mul(mul(source_rotation(begin),inverse(anchor)),matrix(goals[1])),inverse(source_rotation(1))))
    def correction_at(u):
        smooth=u*u*(3-2*u);velocity=u*(1-u)*(1-u)
        return exp_vector([target_log[i]*smooth+tangent[i]*velocity for i in range(3)])
    def world_at(time):
        u=max(0.,min(1.,(time-begin)/(1-begin)))
        return mul(mul(anchor,inverse(source_rotation(begin))),mul(correction_at(u),source_rotation(time)))
    position_begin=0.;position_anchor=[0.,0.,0.]
    position_correction=[2-source_x(1),0.,0.];position_tangent=[0.,0.,0.]
    def position_at(time):
        u=max(0.,min(1.,(time-position_begin)/(1-position_begin)))
        smooth=u*u*(3-2*u);velocity=u*(1-u)*(1-u)
        authored=[source_x(time)-source_x(position_begin),0.,0.]
        return [position_anchor[i]+authored[i]+position_correction[i]*smooth+position_tangent[i]*velocity for i in range(3)]
    previous_position=[0.,0.,0.]
    previous_world=matrix(goals[0]);previous_orientation=goals[0]
    for phase,row in enumerate(selected):
        if phase in [2,4]:
            next_position=position_at(clock);u=(clock-position_begin)/(1-position_begin)
            factor=(1-clock)/(1-position_begin)
            next_tangent=[factor*(position_correction[i]*(6*u*(1-u))+position_tangent[i]*((1-u)*(1-3*u))) for i in range(3)]
            authored_remaining=[source_x(1)-source_x(clock),0.,0.]
            goal=positions[0 if phase==2 else 1]
            position_correction=[goal[i]-next_position[i]-authored_remaining[i] for i in range(3)]
            position_begin=clock;position_anchor=next_position;position_tangent=next_tangent
            next_anchor=world_at(clock)
            velocity_u=numerical_body_derivative(correction_at,(clock-begin)/(1-begin))
            ratio=(1-clock)/(1-begin);tangent=[v*ratio for v in velocity_u]
            anchor=next_anchor;begin=clock
            target_log=log_matrix(mul(mul(mul(source_rotation(begin),inverse(anchor)),matrix(goals[2 if phase==2 else 3])),inverse(source_rotation(1))))
            counts['retarget']+=1
        seconds=first if phase==1 else second if phase==2 else 3 if phase==3 else 1-clock if phase==5 else .125 if phase==6 else 0
        ready=phase!=3
        if ready:clock+=seconds
        assert row['id']==n and row['phase']==phase and row['tick']==phase+1 and row['clock']==clock and row['hold']==int(not ready)
        assert row['scale']==[2,3,-4] and (phase==0 or row['nps1']=='')
        expected_world=world_at(clock)
        near_matrix(matrix(row['orientation']),expected_world,('independent retargeted world path',n,phase))
        near_matrix(matrix(row['root_delta']),mul(inverse(previous_world),expected_world),('retargeted interval delta',n,phase))
        assert abs(sum(v*v for v in row['orientation'])-1)<2e-6
        assert row['root_joint']==[0,0,0,1] and row['root_palette']==identity4
        expected_position=position_at(clock)
        assert max(abs(v-w) for v,w in zip(row['position'],expected_position))<3e-5,('independent paired target/motor position',n,phase)
        expected_motion=[expected_position[i]-previous_position[i] for i in range(3)]
        assert max(abs(v-w) for v,w in zip(row['root_motion'],expected_motion))<3e-5,('consumed translation interval',n,phase)
        expected_palette=child_palette(clock)
        assert max(abs(a-b) for a,b in zip(row['child_palette'],expected_palette))<5e-5,('independent full child CPU palette',n,phase)
        expected_matrix=[0.]*16
        for i in range(3):
            for j in range(3):expected_matrix[j*4+i]=expected_world[i][j]*[2,3,-4][j]
            expected_matrix[12+i]=expected_position[i]
        expected_matrix[15]=1
        assert max(abs(a-b) for a,b in zip(row['world_matrix'],expected_matrix))<1.5e-4,('actual scaled World publication',n,phase)
        if phase in [0,3,4]:
            assert row['orientation']==previous_orientation and row['root_delta']==[0,0,0,1]
            counts['hold' if phase==3 else 'zero']+=1
        if phase==5:
            assert max(abs(a-b) for a,b in zip(row['position'],positions[1]))<3e-5,('paired position deadline',n)
            near_matrix(matrix(row['orientation']),matrix(goals[3]),('original deadline/new endpoint',n));counts['deadline']+=1
        if phase==6:
            near_matrix(matrix(row['root_delta']),mul(inverse(source_rotation(1)),source_rotation(1.125)),('authored post-deadline no target replay',n));counts['post']+=1
        previous_orientation=row['orientation'];previous_world=expected_world;previous_position=expected_position
assert all(counts.values()),counts
print('TRANSFORM_RETARGET_PROCESS dual_target=1 position_hermite=1 consumed_translation=1 matrix_derivative=1 lie_hermite=1 separate_process=1 vectors1024=1 observations7168=1 matrix_oracle=1 raw_nps1=1 noncommuting=1 rebase=1 latest_target=1 no_snap=1 hold_clock=1 zero_time=1 deadline=1 exact_post=1 actual_motor=1 root_stripped=1 full_palette=1 world_publication=1 scale_preserved=1')
