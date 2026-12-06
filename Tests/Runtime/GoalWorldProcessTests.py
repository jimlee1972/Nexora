"""Independent scheduling/scalar-motor/affine oracle for an actual navigation goal World producer."""
import argparse
import json
import math
import random
import struct
import subprocess

parser=argparse.ArgumentParser();parser.add_argument('--exe',required=True);args=parser.parse_args()
rng=random.Random(0x474f414c);scenarios=[]
for n in range(256):
    qs=[]
    for _ in range(2):
        q=[rng.uniform(-1,1) for _ in range(4)];norm=math.hypot(*q);qs.append([v/norm for v in q])
    scenarios.append(([rng.uniform(.5,1.5),rng.uniform(1.5,2.)],qs))
payload='\n'.join(' '.join(map(str,[n,*xs,*qs[0],*qs[1]]))
                  for n,(xs,qs) in enumerate(scenarios))+'\n'
result=subprocess.run([args.exe,'wire'],input=payload,capture_output=True,text=True,timeout=120,check=False)
assert result.returncode==0,result.stderr
assert len(result.stdout)<32*1024*1024
rows=[json.loads(line) for line in result.stdout.splitlines()]
assert len(rows)==6144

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

counts=dict(planning=0,following=0,blocked=0,waiting=0,paused=0,idle=0,omitted=0)
for n,(initial,qs) in enumerate(scenarios):
    xs=initial[:];velocities=[[7.,0.,-3.],[7.,0.,-3.]];grounds=[1,1];bodies=[0,0]
    for phase in range(12):
        dt=.125 if phase==1 else .25
        dispatched=int(phase in (0,1,5,8));collected=int(phase in (1,2,6,9))
        retained={0:2,1:1,5:1,8:1}.get(phase,0)
        submitted=2+int(phase>=5)+int(phase>=8)
        completed=int(phase>=1)+int(phase>=2)+int(phase>=6)+int(phase>=9)
        for agent in range(2):
            row=rows[n*24+phase*2+agent]
            assert (row['id'],row['phase'],row['agent'],row['tick'])==(n,phase,agent,phase+1)
            assert (row['dispatched'],row['collected'],row['retained'],row['frame_agents'])==(
                dispatched,collected,retained,1 if phase==7 else 2)
            assert row['stats']==[submitted,completed,0,0,1,0,1],('actual shared scheduler counters',row)
            included=not(phase==7 and agent==1)
            assert row['included']==int(included)
            planning=(phase==0 or (agent==1 and phase in (1,8)) or (agent==0 and phase==5))
            idle=agent==0 and phase>=10
            moving=False
            if not included:
                status=follow=None;counts['omitted']+=1
            elif planning or idle:
                status=2 if planning else 0;follow=0;velocities[agent]=[0.,0.,0.]
                counts['planning' if planning else 'idle']+=1
            elif phase==3:
                status,follow=3,4;velocities[agent]=[0.,0.,0.];grounds[agent],bodies[agent]=5,0
                counts['waiting']+=1
            elif phase==4:
                status,follow=3,3;velocities[agent]=[0.,0.,0.];counts['paused']+=1
            else:
                moving=True;status=3;speed=2. if phase==1 else 5.;request=speed*dt
                displacement=0. if xs[agent]+request+.05>=4. else request
                xs[agent]+=displacement;follow=1 if displacement else 6
                velocities[agent]=[displacement/dt,0.,0.];grounds[agent],bodies[agent]=1,1
                near(row['requested'],[request,-9.81*dt*dt,0.],'real motor requested interval')
                near(row['actual'],[displacement,0.,0.],'actual floor/tall-wall resolved step')
                counts['following' if displacement else 'blocked']+=1
            assert (row['status'],row['follow'])==(status,follow),('goal/follower phases',n,phase,agent,row)
            if not moving:assert row['requested'] is None and row['actual'] is None
            near(row['position'],[xs[agent],0.,4.],'feet after deferred planning/holds; no catch-up')
            near(row['velocity'],velocities[agent],'actor velocity')
            assert (row['ground'],row['ground_body'])==(grounds[agent],bodies[agent])
            scale=[2.,3.,-4.] if agent==0 else [-2.,.5,3.]
            near(row['root'][:3],[xs[agent],0.,4.],'root follows this actual actor')
            near(row['root'][7:],scale,'retained per-agent mirrored/nonuniform scale')
            q=qs[agent];sign=1. if sum(a*b for a,b in zip(q,row['root'][3:7]))>=0 else -1.
            near(row['root'][3:7],[sign*v for v in q],'retained per-agent host orientation')
            matrix=trs([xs[agent],0.,4.],q,scale)
            near(row['world_matrix'],matrix,'independent per-root TRS')
            near(row['child_world'],compose(matrix,child_matrix),'full inherited affine/shear')
            near(row['child_local'],child,'unchanged local child')
            near(row['sentinel'],sentinel,'unrelated sibling')
            assert row['hierarchy']==[1,1,1] and row['sentinel_components']==[1,78,9]
            assert row['child_light']==(2.5 if agent==0 else 3.5) and row['scene_active']==1
assert all(v>0 for v in counts.values()),counts
print('GOAL_WORLD_PROCESS separate_process=1 vectors256=1 observations6144=1 agents2=1 '
      'actual_jobs=1 deferred_planning=1 shared_budget=1 query_counters=1 latest_goal=1 '
      'omission=1 replan=1 scalar_motion=1 actual_motor=1 collision=1 hold=1 no_catchup=1 '
      'world_publication=1 matrix_oracle=1 rotation_scale=1 child_affine=1 child_local=1 '
      'hierarchy=1 sentinel=1 scene_lifecycle=1')
