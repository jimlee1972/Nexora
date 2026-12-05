"""Independent FNV/schema/PRSN/EVS1 bytes; only the native peer uses engine codecs."""
import argparse
import json
import struct
import subprocess

def schema_hash(identity, version, fields):
    data=struct.pack('<IH',identity,version)
    data+=b''.join(struct.pack('<HBBB',number,kind,required,0) for number,kind,required in fields)
    value=14695981039346656037
    for byte in data:value=((value^byte)*1099511628211)&((1<<64)-1)
    return value

def snapshot(identity,version,digest,frame,fields):
    return struct.pack('<IIHQQH',0x4e535250,identity,version,digest,frame,len(fields))+b''.join(
        struct.pack('<HBI',number,kind,len(payload))+payload for number,kind,payload in fields)

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
r=subprocess.run([a.exe,'--samples'],capture_output=True,text=True,timeout=5)
assert r.returncode==0,r.stderr
actual=json.loads(r.stdout);assert len(actual)==2
inner_hash=schema_hash(7,1,[(1,3,1)])
outer_hash=schema_hash(0x31535645,1,[(i,3,0) for i in range(1,65)]+[(65,3,1)])
left=struct.pack('<II',2,1)+snapshot(7,1,inner_hash,0,[(1,3,b'\xcc')])
right=struct.pack('<II',9,4)+snapshot(7,1,inner_hash,0,[(1,3,b'\xa1\xb2'),(999,1,b'\x03')])
metadata=struct.pack('<IIHQQH',0x31535645,7,1,inner_hash,9,2)
for index,value in enumerate(actual):
    expected=snapshot(0x31535645,1,outer_hash,77+index,[(1,3,left),(2,3,right),(65,3,metadata)])
    assert bytes.fromhex(value)==expected
print('NETWORK_ENTITY_VIEW_SNAPSHOT_PROCESS independent_bytes=1 separate_process=1 schema_hash=1 canonical_slots=1 inner_id0=1 epoch_frame=1 opaque=1')
