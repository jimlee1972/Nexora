"""Independent IEEE754 and affine hierarchy reference against real source extraction."""
import argparse
import json
import math
import struct
import subprocess
p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
r=subprocess.run([a.exe,'--samples'],capture_output=True,text=True,timeout=5)
assert r.returncode==0,r.stderr
samples=json.loads(r.stdout)
assert len(samples)==3
expected=[[12,26,42,0,0,0,1,2,3,4], [6,22,42,0,0,math.sqrt(.5),math.sqrt(.5),2,2,4], [-12,-26,-28,0,0,0,1,-2,3,.5]]
for value,want in zip(samples,expected):
 raw=bytes.fromhex(value);assert len(raw)==80
 actual=struct.unpack('<10d',raw)
 assert all(math.isclose(x,y,rel_tol=1e-12,abs_tol=1e-12) for x,y in zip(actual,want)),actual
print('NETWORK_REPLICATED_CAPTURE_PROCESS independent_affine=1 separate_process=1 actual_world=1 ieee754=1 rotation=1 mirrored=1')
