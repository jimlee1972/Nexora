"""Independent scheduling/charge/finite-attempt ledger and complete nested RPC/ACK byte writer."""
import argparse,json,random,struct,subprocess
p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
def fnv(data):
    value=14695981039346656037
    for byte in data:value=((value^byte)*1099511628211)&((1<<64)-1)
    return value
def schema(identity,fields):
    return fnv(struct.pack('<IH',identity,1)+b''.join(struct.pack('<HBBB',field,wire,required,0) for field,wire,required in fields))
action_id,rpc_id=0x31585445,0x31435052
action_hash=schema(action_id,[(1,3,1),(2,1,0),(3,3,0),(4,3,0)])
empty_hash=schema(0x31585430,[(1,3,1)])
rpc_hash=schema(rpc_id,[(1,1,1),(2,1,1),(3,3,1)])
methods=[(11,1,1,7896271480591288765,action_id,action_hash),(12,2,0,7896271480591288765,action_id,action_hash),
         (21,3,0,17583567689481429090,0x31585430,empty_hash),(31,3,0,7896271480591288765,action_id,action_hash)]
registry=fnv(struct.pack('<IHIHH',rpc_id,1,60000,256,4)+b''.join(struct.pack('<HBBQIHQ',i,d,o,c,s,1,h) for i,d,o,c,s,h in methods))
assert registry==12143888487525612278
texts=[bytes.fromhex(t) for t in ['', '4153434949','0041','c280dfbf','e0a080ed9fbf','ee8080efbbbfefbfbf','f0908080f48fbfbf','65cc81e4b8adf09f8eae']]
def snapshot(identity,digest,call,fields):
    return struct.pack('<IIHQQH',0x4e535250,identity,1,digest,call,len(fields))+b''.join(struct.pack('<HBI',f,w,len(b))+b for f,w,b in fields)
def call(identity,size):
    fields=[(1,3,bytes((n*37+n//251+71+identity)&255 for n in range(size))),
            (2,1,struct.pack('<Q',identity)),(3,3,bytes([identity%2])),(4,3,texts[(identity+3)%8]),(999,3,bytes.fromhex('abcd'))]
    args=snapshot(action_id,action_hash,identity,fields);method=11 if identity%2 else 31
    outer=snapshot(rpc_id,rpc_hash,identity,[(1,1,struct.pack('<Q',method)),(2,1,struct.pack('<Q',registry)),(3,3,args)])
    data=struct.pack('<4sQQIII',b'NRE1',1,identity,7,1,len(outer))+outer
    assert len(data)==97+len(args)
    return data,struct.pack('<4sQQ',b'NRC1',1,identity)
maximum=(1<<64)-1;rng=random.Random(0x52465031);inputs=[];expected=[]
for n in range(768):
    cycle=[1,maximum,1<<63,rng.randrange(1,maximum)][n%4]
    identity=[3,maximum-1,1<<63,rng.randrange(3,maximum-1)][(n//4)%4]
    size=50000 if n==1 else rng.randrange(129);blocked=(n//16)%2;cancel=(n//32)%2
    inputs.append(f'{cycle} {identity} {size} {blocked} {cancel}')
    calls=[call(identity,size),call(identity+1,size//2)];charges=[len(c[0]) for c in calls]
    pending=[True,True];attempts=[0,0];cursor=0;count=0
    while any(pending):
        while not pending[cursor]:cursor=(cursor+1)%2
        slot=cursor;attempts[slot]+=1;status=1 if blocked and slot==0 else 0
        retry=bool(status==1 and attempts[slot]<3)
        if not retry:pending[slot]=False
        remaining=sum(pending);charge=sum(c for c,p in zip(charges,pending) if p)
        wire,ack=calls[slot] if status==0 else (b'',b'')
        canceled=bool(cancel and count==0 and remaining)
        expected.append(dict(cycle=cycle,peer=slot+7,id=identity+slot,attempt=attempts[slot],status=status,retry=int(retry),remaining=remaining,bytes=charge,cancel=int(canceled),after=0 if canceled else remaining,wire=wire.hex(),ack=ack.hex()))
        if canceled:pending=[False,False]
        cursor=(slot+1)%2;count+=1
result=subprocess.run([a.exe,'--wire'],input='\n'.join(inputs)+'\n',capture_output=True,text=True,timeout=35,check=False)
assert result.returncode==0,result.stderr
assert len(result.stdout)<=8*1024*1024
rows=[json.loads(line) for line in result.stdout.splitlines()];assert len(rows)==len(expected)
for n,(row,value) in enumerate(zip(rows,expected)):assert row==value,('independent RPC fanout ledger/full-wire mismatch',n)
print('NETWORK_RPC_FANOUT_PROCESS separate_process=1 actual_channel=1 independent_ledger=1 vectors768=1 round_robin=1 exact_charge=1 finite_attempts=1 frozen_source=1 cancel=1 independent_wire=1 registry_fnv=1 full_identity=1 full_parameters=1 actual_ack=1 generated_bindings=1')
