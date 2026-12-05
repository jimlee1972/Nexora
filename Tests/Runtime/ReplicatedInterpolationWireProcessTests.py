"""Independent analytic lerp/shortest-arc rotation reference against actual World captures."""
import argparse
import json
import math
import subprocess


def main():
    p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
    result=subprocess.run([a.exe,'--samples'],capture_output=True,text=True,timeout=5)
    assert result.returncode==0,result.stderr
    samples=json.loads(result.stdout)
    times=[0,25,50,75,100,101,(1<<64)-1]
    assert len(samples)==len(times)
    for row,time in zip(samples,times):
        t=min(100,time)/100
        left=right=0 if time==0 else 100 if time>=100 else None
        if left is None:left,right=0,100
        assert row[:10]==[time,1,2,left,right,int(time>100),0,7,1,2]
        expected=[10*t,20*t,30*t,0,0,math.sin(math.pi*t/4),math.cos(math.pi*t/4),1+2*t,2+2*t,3+2*t]
        assert all(math.isclose(x,y,rel_tol=1e-12,abs_tol=1e-12) for x,y in zip(row[10],expected)),row
    print('NETWORK_REPLICATED_INTERPOLATION_PROCESS independent_math=1 separate_process=1 actual_world=1 '
          'lerp=1 slerp=1 clamp=1 uint64_max=1')


if __name__=='__main__':main()
