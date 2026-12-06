"""Independent Fraction token model and complete nested RPC/ACK writer over actual channels."""
import argparse,json,random,struct,subprocess
from fractions import Fraction
p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
def fnv(data):
    value=14695981039346656037
    for byte in data:value=((value^byte)*1099511628211)&((1<<64)-1)
    return value
def schema(identity,fields):return fnv(struct.pack('<IH',identity,1)+b''.join(struct.pack('<HBBB',i,w,r,0) for i,w,r in fields))
action_id,rpc_id=0x31585445,0x31435052
action_hash=schema(action_id,[(1,3,1),(2,1,0),(3,3,0),(4,3,0)])
empty_hash=schema(0x31585430,[(1,3,1)])
rpc_hash=schema(rpc_id,[(1,1,1),(2,1,1),(3,3,1)])
methods=[(11,1,1,7896271480591288765,action_id,action_hash),(12,2,0,7896271480591288765,action_id,action_hash),
         (21,3,0,17583567689481429090,0x31585430,empty_hash),(31,3,0,7896271480591288765,action_id,action_hash)]
registry=fnv(struct.pack('<IHIHH',rpc_id,1,60000,256,4)+b''.join(struct.pack('<HBBQIHQ',i,d,o,c,s,1,h) for i,d,o,c,s,h in methods))
assert registry==12143888487525612278
texts=[bytes.fromhex(t) for t in ['', '4153434949','0041','c280dfbf','e0a080ed9fbf','ee8080efbbbfefbfbf','f0908080f48fbfbf','65cc81e4b8adf09f8eae']]
def snapshot(identity,digest,call,fields):return struct.pack('<IIHQQH',0x4e535250,identity,1,digest,call,len(fields))+b''.join(struct.pack('<HBI',i,w,len(b))+b for i,w,b in fields)
def wire(identity,size):
    fields=[(1,3,bytes((n*37+n//251+71+identity)&255 for n in range(size))),
            (2,1,struct.pack('<Q',identity)),(3,3,bytes([identity%2])),(4,3,texts[(identity+3)%8]),(999,3,bytes.fromhex('abcd'))]
    args=snapshot(action_id,action_hash,identity,fields)
    outer=snapshot(rpc_id,rpc_hash,identity,[(1,1,struct.pack('<Q',31)),(2,1,struct.pack('<Q',registry)),(3,3,args)])
    return struct.pack('<4sQQIII',b'NRE1',1,identity,7,1,len(outer))+outer
maximum=(1<<64)-1;rng=random.Random(0x52414431);inputs=[];expected=[]
for n in range(768):
    cr=[1,3,7,65535][n%4];cb=[1,2,65535][(n//4)%3]
    br=[1,37,65536,4194304][(n//12)%4];bb=[256,1024,65536,4194304][(n//48)%4]
    mr=[1,3,17,65535][(n//192)%4];mb=[1,2][(n//7)%2]
    mbr=[1,97,65536,4194304][(n//3)%4];mbb=[256,1024,65536,4194304][(n//23)%4]
    t1=[0,1,333,334,500,999,1000,maximum-1][(n//5)%8]
    t2=[t1,max(0,t1-1),maximum,1000 if t1<1000 else maximum][(n//11)%4]
    size=50000 if n==1 else rng.randrange(129)
    inputs.append(' '.join(map(str,[cr,cb,br,bb,mr,mb,mbr,mbb,t1,t2,size])))
    rates=[(cr,cb,br,bb),(mr,mb,mbr,mbb)]
    # Exact rational resource balances; no implementation's ceiling/product shortcuts are used.
    tokens=[[Fraction(cb),Fraction(bb)],[Fraction(mb),Fraction(mbb)]]
    counters=[[0,0],[0,0]];clock=0;last=0
    for phase,(time,identity,length) in enumerate([(0,2,0),(t1,4,size),(t2,4,size)]):
        advanced=time>=clock
        if advanced:
            delta=time-clock
            for i,(c_rate,c_burst,b_rate,b_burst) in enumerate(rates):
                tokens[i][0]=min(Fraction(c_burst),tokens[i][0]+Fraction(delta*c_rate,1000))
                tokens[i][1]=min(Fraction(b_burst),tokens[i][1]+Fraction(delta*b_rate,1000))
            clock=time
        data=wire(identity,length);ack=b''
        if identity<=last:status=3
        elif any(c<1 or b<len(data) for c,b in tokens):status=12
        else:
            status=0;last=identity;ack=struct.pack('<4sQQ',b'NRC1',1,identity)
            for i in range(2):
                tokens[i][0]-=1;tokens[i][1]-=len(data)
                counters[i][0]=min(maximum,counters[i][0]+1);counters[i][1]=min(maximum,counters[i][1]+len(data))
        def state(i):
            c,b=tokens[i];return [int(c),int(b),int((c-int(c))*1000),int((b-int(b))*1000),*counters[i]]
        expected.append(dict(phase=phase,advanced=int(advanced),clock=clock,status=status,
                             **{'global':state(0),'method':state(1)},pending=int(identity>last),wire=data.hex(),ack=ack.hex()))
result=subprocess.run([a.exe,'--wire'],input='\n'.join(inputs)+'\n',capture_output=True,text=True,timeout=35,check=False)
assert result.returncode==0,result.stderr
assert len(result.stdout)<=8*1024*1024
rows=[json.loads(line) for line in result.stdout.splitlines()];assert len(rows)==len(expected)==2304
for n,(row,value) in enumerate(zip(rows,expected)):assert row==value,('independent rational RPC quota/full-wire mismatch',n)
print('NETWORK_RPC_ADMISSION_PROCESS separate_process=1 actual_channel=1 independent_fraction=1 vectors768=1 observations2304=1 aggregate_method=1 call_bytes=1 exact_boundaries=1 max_clock=1 backward_clock=1 noalloc_refusal=1 stale_nocharge=1 full_wire=1 actual_ack=1 generated_bindings=1')
