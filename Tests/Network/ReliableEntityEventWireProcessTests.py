"""Independent NRE1/PRSN/NRC1 byte, schema-hash and commit ledger over actual native RMC."""
import argparse,json,random,struct,subprocess
p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
metadata=struct.pack('<IH',0x31564552,1)+struct.pack('<HBBB',1,3,1,0)+struct.pack('<HBBB',2,1,0,0)
h=14695981039346656037
for byte in metadata:h=((h^byte)*1099511628211)&((1<<64)-1)
r=random.Random(0x4e524531)
inputs=[(1,1,0),((1<<64)-1,1,65445),(1,(1<<64)-1,4)]+[(r.randrange(1,1<<64),r.choice([1,2,(1<<64)-1]),r.randrange(0,129)) for _ in range(765)]
run=subprocess.run([a.exe,'--wire'],input=''.join(f'{i} {e} {s}\n' for i,e,s in inputs),text=True,capture_output=True,timeout=30)
assert run.returncode==0,run.stderr
rows=[json.loads(line) for line in run.stdout.splitlines()];assert len(rows)==len(inputs)==768
for (identity,epoch,size),row in zip(inputs,rows):
    fields=[(1,3,bytes((i*37+i//251+17+identity)&255 for i in range(size))),(2,1,struct.pack('<Q',identity)),(999,3,bytes.fromhex('abcd'))]
    payload=struct.pack('<IIHQQH',0x4e535250,0x31564552,1,h,identity,3)+b''.join(struct.pack('<HBI',field,wire,len(value))+value for field,wire,value in fields)
    expected=b'NRE1'+struct.pack('<QQIII',epoch,identity,7,epoch&0xffffffff,len(payload))+payload
    assert bytes.fromhex(row['wire'])==expected and len(expected)==91+size
    assert bytes.fromhex(row['ack'])==b'NRC1'+struct.pack('<QQ',epoch,identity)
    assert row['pending']==row['bytes']==0 and row['commit']==identity
# Independent malformed/identity/schema corpus; every refusal leaves all receiver state unchanged.
base=bytes.fromhex(rows[0]['wire'])
invalid=[]
def changed(offset,fmt,value,result):
    data=bytearray(base);struct.pack_into(fmt,data,offset,value);invalid.append((bytes(data),result))
invalid.extend([(b'X'+base[1:],5),(base[:59],5),(base+b'\0',5)])
changed(28,'<I',len(base)-31,5)
changed(4,'<Q',2,7)
changed(12,'<Q',0,5)
changed(20,'<I',0xffffffff,5)
changed(24,'<I',0,5)
changed(32+4,'<I',0,6)
changed(32+8,'<H',2,6)
changed(32+10,'<Q',h^1,6)
changed(32+18,'<Q',2,6)
changed(32+26,'<H',257,6)
changed(32+26,'<H',0,6)
changed(32+28+2,'<B',0,6)
changed(32+28+3,'<I',0xffffffff,6)
# source0 has an empty body: second TLV starts immediately after first7-byte header.
changed(32+28+7,'<H',1,6)
changed(32+28+7+7+8+2,'<B',0,6)
run=subprocess.run([a.exe,'--decode'],input=''.join(data.hex()+'\n' for data,_ in invalid),text=True,capture_output=True,timeout=15)
assert run.returncode==0,run.stderr
results=[list(map(int,line.split())) for line in run.stdout.splitlines()]
assert len(results)==len(invalid)
for (data,expected),result in zip(invalid,results):assert result==[expected,1],(data.hex(),result,expected)
print('NETWORK_RELIABLE_ENTITY_EVENT_PROCESS separate_process=1 independent_bytes=1 schema_hash=1 vectors768=1 maximum=1 commit_ledger=1 opaque=1 malformed_oracle=1')
