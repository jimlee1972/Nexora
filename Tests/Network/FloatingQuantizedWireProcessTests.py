"""Manual-Action-only independent Fraction/IEEE-bit/FNV/PRSN process oracle."""
import argparse,json,random,struct,subprocess
from fractions import Fraction as F
def fraction(bits,width):
 p,bias=(23,127) if width==32 else (52,1023);sign=-1 if bits>>(width-1) else 1;e=(bits>>p)&((1<<(width-p-1))-1);m=(bits&((1<<p)-1))|(1<<p if e else 0);power=(e-bias if e else 1-bias)-p
 return sign*F(m)*(2**power if power>=0 else F(1,2**-power))
def nearest(v,even=False):
 n,r=divmod(v.numerator,v.denominator);return n+(2*r>v.denominator or (2*r==v.denominator and (not even or n%2)))
def ieee(v,width):
 if not v:return 0
 p,bias=(23,127) if width==32 else (52,1023);sign=int(v<0)<<(width-1);v=abs(v);e=v.numerator.bit_length()-v.denominator.bit_length()
 if v<F(2)**e:e-=1
 shift=p-max(e,1-bias);m=nearest(v*F(2)**shift,True)
 if e<1-bias:return sign+m
 if m==(1<<(p+1)):m>>=1;e+=1
 return sign+((e+bias)<<p)+(m-(1<<p))
def pair(bits,width,lo,hi,n):
 levels=(1<<n)-1;v=fraction(bits,width);code=nearest((v-lo)*levels/(hi-lo)) if lo!=hi else 0
 return code,ieee(F(lo)+F(code*(hi-lo),levels),width)

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
r=random.Random(0x46513131)
f32=[0,0x80000000,1,0x80000001,0x41000000,0xc1000000,0x41800000,0xc1800000,0x3f000000,0xbf000000,0x3eaaaaab]
f64=[0,0x8000000000000000,1,0x8000000000000001,0x4080000000000000,0xc080000000000000,0x4090000000000000,0xc090000000000000,0x3fe0000000000000,0xbfe0000000000000,0x3fd5555555555555]
inputs=[]
for i in range(768):
 family=[32,64,3][i%3];width=64 if family==64 else 32;precision=53 if width==64 else 24;limit=1<<precision
 bits=(i//3)%precision+1
 if i<3*precision:
  lo,hi=-limit,limit;pool=f64 if width==64 else f32;values=[pool[(i+n)%len(pool)] for n in range(3)]
 else:
  lo=r.randrange(-limit,limit);hi=r.randrange(lo,limit+1)
  if i%17==0:hi=lo
  values=[ieee(F(r.randrange(lo*1024,hi*1024+1),1024),width) for n in range(3)]
  if lo<=0<=hi and i%11==0:values[0]=(1<<(width-1)) if i%2 or hi==0 else 1
 if family!=3:values[1:]=[0,0]
 inputs.append((family,lo,hi,bits,*values))
result=subprocess.run([a.exe,'--wire'],input=''.join(' '.join(map(str,row))+'\n' for row in inputs),capture_output=True,text=True,timeout=25)
assert result.returncode==0,result.stderr
rows=[json.loads(line) for line in result.stdout.splitlines()];assert len(rows)==len(inputs)==768
meta=struct.pack('<IH',0x31514646,1)+b''.join(struct.pack('<HBBB',identity,3,int(identity==1),0) for identity in [1,2,3,4]);h=14695981039346656037
for b in meta:h=((h^b)*1099511628211)&((1<<64)-1)
for identity,(data,row) in enumerate(zip(inputs,rows),1):
 family,lo,hi,bits,*values=data;width=64 if family==64 else 32
 pairs=[pair(value,width,lo,hi,bits) for value in (values if family==3 else values[:1])]
 payload=b''.join(code.to_bytes((bits+7)//8,'little') for code,_ in pairs)
 fields=[(1,bytes((i*37+i//251+17)&255 for i in range(8))),({32:2,64:3,3:4}[family],payload),(999,bytes.fromhex('abcd'))]
 wire=struct.pack('<IIHQQH',0x4e535250,0x31514646,1,h,identity,len(fields))+b''.join(struct.pack('<HBI',field,3,len(value))+value for field,value in fields)
 assert bytes.fromhex(row['wire'])==wire,(identity,data,row)
 assert row['bits']==[value for _,value in pairs]+([0,0] if family!=3 else []),(identity,data,row)
print('NETWORK_FLOATING_QUANTIZED_PROCESS separate_process=1 fraction_oracle=1 ieee_bits=1 independent_bytes=1 schema_hash=1 vectors768=1 all_widths=1 constants=1 scalar_vector=1')
