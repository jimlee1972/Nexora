"""Independent application/generation/event state machine against a separate native owner."""
import argparse
import json
import subprocess
p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
r=subprocess.run([a.exe,'--events'],capture_output=True,text=True,timeout=8)
assert r.returncode==0,r.stderr
rows=json.loads(r.stdout);assert len(rows)==6
current={};history={};last=0
for index,row in enumerate(rows):
    identity=index+1
    desired={} if index==2 else {7:(2 if index==4 else 1,index+1)}
    error=9 if any(generation<history.get(entity,0) for entity,(generation,_) in desired.items()) else 0
    spawned=[];updated=[];departed=[]
    if not error:
        for entity,(generation,_) in current.items():
            if entity not in desired or desired[entity][0]!=generation:departed.append([entity,generation])
        for entity,(generation,data) in desired.items():
            if entity not in current or current[entity][0]!=generation:spawned.append([entity,generation])
            elif current[entity][1]!=data:updated.append([entity,generation])
            history[entity]=max(generation,history.get(entity,0))
        current=desired;last=identity
    expected=[1,identity,error,1,last,identity,len(history),[[entity,generation,data] for entity,(generation,data) in desired.items()],spawned,updated,departed]
    assert row==expected,(row,expected)
print('NETWORK_ENTITY_VIEW_STREAM_PROCESS independent_state=1 separate_process=1 actual_owner=1 lifecycle=1 history=1 ack_separate=1 owning_event=1')
