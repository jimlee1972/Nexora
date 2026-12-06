"""Independent arbitrary-precision integer oracle against a separate native codec process."""
import argparse
import json
import random
import subprocess

LOW=-(1<<63)
HIGH=(1<<63)-1
cases=[]
for bits in range(1,64):
    for minimum,maximum,wire in [(LOW,HIGH,2),(0,HIGH,1),(-100,100,2),(0,1000,1),(9,9,2),(LOW,LOW+2,2),(HIGH-2,HIGH,2)]:
        values={minimum,maximum,(minimum+maximum)//2}
        if minimum<maximum:values.update([minimum+1,maximum-1])
        if minimum<=0<=maximum:values.add(0)
        if minimum<=-1<=maximum:values.add(-1)
        for value in sorted(values):cases.append((minimum,maximum,bits,wire,value))
for bits in [0,64,255]:cases.append((0,1000,bits,1,10))
cases.extend([(2,1,7,2,1),(-1,1,1,1,0),(0,100,7,3,10),(0,100,7,4,10),(0,100,7,0,10),(-100,100,7,2,-101),(-100,100,7,2,101)])
rng=random.Random(0x514e4650)
while len(cases)<8192:
    minimum=rng.randint(LOW,HIGH)
    maximum=rng.randint(minimum,HIGH)
    bits=rng.randint(1,63)
    wire=1 if minimum>=0 and rng.randrange(2) else 2
    value=rng.randint(minimum,maximum)
    cases.append((minimum,maximum,bits,wire,value))
assert len(cases)==8192

def nearest(numerator,denominator):
    quotient,remainder=divmod(numerator,denominator)
    return quotient+int(2*remainder>=denominator)

def reference(row):
    minimum,maximum,bits,wire,value=row
    if bits<1 or bits>63 or minimum>maximum or wire==3:error=1
    elif wire not in (1,2) or (wire==1 and minimum<0):error=2
    elif not minimum<=value<=maximum:error=3
    else:error=0
    if error:return [error,'55',99,-1,1]
    levels=(1<<bits)-1
    span=maximum-minimum
    code=nearest((value-minimum)*levels,span) if span else 0
    decoded=minimum+(nearest(code*span,levels) if span else 0)
    return [0,code.to_bytes((bits+7)//8,'little').hex(),decoded,0,0]

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
request=''.join(' '.join(map(str,row))+'\n' for row in cases)
r=subprocess.run([a.exe,'--probe'],input=request,capture_output=True,text=True,timeout=15)
assert r.returncode==0,r.stderr
actual=[json.loads(line) for line in r.stdout.splitlines()]
assert len(actual)==len(cases)
for row,observed in zip(cases,actual):
    expected=reference(row)
    assert observed==expected,(row,observed,expected)
print('NETWORK_QUANTIZED_FIELD_PROCESS independent_bigint=1 separate_process=1 cases8192=1 widths63=1 signed_full=1 errors=1 exact_bytes=1 reconstruction=1')
