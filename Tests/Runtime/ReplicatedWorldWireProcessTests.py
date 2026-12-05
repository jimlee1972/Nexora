"""Independent IEEE754/schema bytes and strict typed transform refusal across native processes."""
import argparse
import struct
import subprocess


def main():
    p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
    def native(arguments,raw=None):
        r=subprocess.run([a.exe,*arguments],input=raw,capture_output=True,timeout=5)
        assert r.returncode==0,r.stderr.decode(errors='replace')
        return r.stdout
    golden=[-0.0,2.5,-3.0,0.0,0.0,0.0,1.0,-2.0,3.0,0.5]
    wire=struct.pack('<10d',*golden)
    assert native(['--emit','transform'])==wire
    assert native(['--decode'],wire)==wire
    scaled=golden.copy();scaled[6]=2.0
    assert native(['--decode'],struct.pack('<10d',*scaled))==wire
    h=14695981039346656037
    for b in struct.pack('<IHHBBB',0x3152544e,1,1,3,1,0):h=((h^b)*1099511628211)&((1<<64)-1)
    assert native(['--emit','schema'])==struct.pack('<4sIHQQQHI',b'NEV1',0x3152544e,1,h,1,1,0,0)
    invalid=[wire[:n] for n in range(80)]+[wire+b'\x00']
    for index,value in [(0,float('nan')),(2,float('inf')),(3,float('-inf')),(7,0.0),(8,1e-7),(9,1e7),(0,1e9+1),(3,1e6+1)]:
        values=golden.copy();values[index]=value;invalid.append(struct.pack('<10d',*values))
    values=golden.copy();values[3:7]=[0.0]*4;invalid.append(struct.pack('<10d',*values))
    for raw in invalid:assert native(['--decode'],raw)==b'REFUSED\n'
    print('NETWORK_REPLICATED_WORLD_PROCESS independent_transform=1 separate_process=1 ieee754=1 '
          'schema_hash=1 normalization=1 negative_zero=1 invalid=1')


if __name__=='__main__':main()
