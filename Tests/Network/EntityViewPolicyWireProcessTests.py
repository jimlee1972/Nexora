"""Independent privacy/initial-value/absence and policy-fingerprint reference."""
import argparse
import json
import struct
import subprocess

def fnv(data):
    value=14695981039346656037
    for byte in data:value=((value^byte)*1099511628211)&((1<<64)-1)
    return value
schema=fnv(struct.pack('<IH',0x31504645,1)+b''.join(struct.pack('<HBBB',i,3,int(i==1),0) for i in range(1,5)))
fingerprint=fnv(struct.pack('<IIHQ',0x3150464e,0x31504645,1,schema)+b''.join(struct.pack('<HB',i,flags) for i,flags in enumerate([0,1,2,3],1)))
def reference(index,viewer,owner,previous=None,absent=False):
    fields={} if index==4 else {i:index*10+i for i in range(1,5) if not absent or i<3}
    old_fields={} if previous is None or not previous[5] else dict(previous[5][0][2])
    same=previous is not None and bool(previous[5])
    old_owner=previous[4][0][2] if same else None
    filtered={}
    for field in range(1,5):
        private=field in (2,4)
        if private and owner!=viewer:continue
        source=old_fields if field in (3,4) and same and (not private or old_owner==viewer) else fields
        if field in source:filtered[field]=source[field]
    ownership=[] if index==4 else [[7,1,owner]]
    entities=[] if index==4 else [[7,1,[[key,value] for key,value in filtered.items()]]]
    return [viewer,1,index+1,fingerprint,ownership,entities]
p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
r=subprocess.run([a.exe,'--views'],capture_output=True,text=True,timeout=8);assert r.returncode==0,r.stderr
rows=json.loads(r.stdout);assert len(rows)==8
prior=None
for index in range(6):
    expected=reference(index,7,8 if index==2 else 7,prior)
    assert rows[index]==expected,(rows[index],expected)
    prior=expected
assert rows[6]==reference(0,8,7)
absent=reference(0,7,7,absent=True)
assert rows[7]==reference(1,7,7,absent)
print('NETWORK_ENTITY_VIEW_POLICY_PROCESS independent_policy=1 separate_process=1 owner_only=1 initial_only=1 absence=1 role_change=1 fingerprint=1')
