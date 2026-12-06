"""Independent finite-attempt round-robin ledger against native scheduling observations."""
import argparse
import json
import subprocess

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
r=subprocess.run([a.exe,'--trace'],capture_output=True,text=True,timeout=15)
assert r.returncode==0,r.stderr
actual=json.loads(r.stdout)
# Source accounting from NEV1/PRSN/TLV formats and host-only identity/ownership rows.
full=40+12+28+4*(7+1)+16+16
empty=40+16
assert (full,empty)==(144,56)
peers={7:{'epoch':1,'last':2,'pending':[1,2]},8:{'epoch':1,'last':0,'pending':[]}}
cycle=0
jobs=[]
cursor=0
held=None
rows=[]
def begin(identity,offers):
    global cycle,jobs,cursor
    assert identity>cycle and held is None
    cycle=identity;cursor=0
    jobs=[dict(viewer=viewer,frame=frame,epoch=epoch,charge=charge,attempt=0,done=False) for viewer,frame,epoch,charge in offers]
def pump():
    global cursor,held
    if held is not None:return
    while jobs[cursor]['done']:cursor=(cursor+1)%len(jobs)
    job=jobs[cursor];peer=peers[job['viewer']]
    job['attempt']+=1
    if job['epoch']!=peer['epoch']:status=3
    elif job['frame']<=peer['last']:status=2
    elif len(peer['pending'])>=2:status=1
    else:
        status=0;peer['last']=job['frame'];peer['pending'].append(job['frame'])
    retry=status==1 and job['attempt']<2
    job['done']=not retry
    held=[job['viewer'],job['attempt'],status,int(retry),job['frame'],job['epoch'],peer['epoch']]
    cursor=(cursor+1)%len(jobs)
def take():
    global held
    result=held;held=None;return result
def point(name,event=None):
    pending=[job for job in jobs if not job['done']]
    rows.append([name,cycle,len(pending),sum(job['charge'] for job in pending),int(held is not None),*(event or [0,0,-1,0,0,0,0]),peers[7]['last'],peers[8]['last']])
def cancel():
    for job in jobs:job['done']=True
begin(1,[(7,3,1,full),(8,3,1,full)]);point('begin')
pump();point('held');pump();point('retry7',take())
pump();point('done8',take());pump();point('exhaust7',take())
begin(2,[(8,4,1,full),(7,4,1,full)]);pump();point('partial8',take());cancel();point('cancel')
begin(3,[(7,3,1,full),(8,5,1,empty)]);peers[7]=dict(epoch=2,last=0,pending=[])
pump();point('epoch7',take());pump();cancel();point('cancel_held');point('cancel_event',take())
begin((1<<64)-1,[(7,1,2,empty)]);pump();point('maximum',take())
assert actual==rows,(actual,rows)
print('NETWORK_ENTITY_VIEW_FANOUT_PROCESS independent_round_robin=1 separate_process=1 charge_ledger=1 event_gate=1 finite_retry=1 frozen_frame=1 cancel=1 epochs=1 max_cycle=1')
