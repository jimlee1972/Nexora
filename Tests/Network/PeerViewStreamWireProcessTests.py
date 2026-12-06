"""Independent actual-ACK candidate-cache/charge/initial-value state machine."""
import argparse
import json
import subprocess

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
r=subprocess.run([a.exe,'--trace'],capture_output=True,text=True,timeout=15)
assert r.returncode==0,r.stderr
observed=json.loads(r.stdout)
actions=['initial','submit1','receive1','ack1','submit2','submit3','backpressure4','ack2','abandon','late3','submit4','receive4','ack4','reset2','submit_new1']
# Explicit wire algebra, independent of native cache/accounting: NEV1 header40 + entry12 +
# PRSN header28 + four TLVs (7+1 each), plus viewer/hash16 and ownership row16.
charge=40+12+28+4*(7+1)+16+16
assert charge==144
profiles={}
last=ack=current=0
epoch=1
expected=[]
for action in actions:
    if action.startswith('submit'):
        identity=1 if action=='submit_new1' else int(action[-1])
        initial=profiles[ack] if ack else (identity-1)*10+3
        profiles[identity]=initial
        last=identity
    elif action in ('receive1','receive4','late3'):
        current={'receive1':1,'receive4':4,'late3':3}[action]
    elif action in ('ack1','ack2','ack4'):
        ack=int(action[-1])
        if action=='ack2':current=2
        profiles={identity:initial for identity,initial in profiles.items() if identity>=ack}
    elif action=='abandon':
        profiles={identity:initial for identity,initial in profiles.items() if identity==ack}
    elif action=='reset2':
        epoch=2;profiles={};last=ack=current=0
    # Capacity refusal and stale retired ACK do not advance source/confirmation state.
    expected.append([action,epoch,last,ack,len(profiles),charge*len(profiles),ack,profiles[ack] if ack else -1,current])
assert observed==expected,(observed,expected)
print('NETWORK_PEER_VIEW_STREAM_PROCESS independent_cache=1 separate_process=1 charge_algebra=1 actual_ack=1 unconfirmed=1 prune=1 abandon=1 late_ack=1 epochs=1 initial_values=1')
