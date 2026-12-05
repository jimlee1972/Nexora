"""Independent little-endian NEV1/PRSN bytes against separate native processes."""
import argparse
import struct
import subprocess


def main():
    p=argparse.ArgumentParser();p.add_argument('--exe',required=True);a=p.parse_args()
    def native(arguments, raw=None):
        r=subprocess.run([a.exe,*arguments],input=raw,capture_output=True,timeout=5)
        assert r.returncode==0,r.stderr.decode(errors='replace')
        return r.stdout
    h=14695981039346656037
    for b in struct.pack('<IHHBBB',7,1,1,3,1,0):
        h=((h^b)*1099511628211)&((1<<64)-1)
    def snapshot(frame, fields):
        result=struct.pack('<4sIHQQH',b'PRSN',7,1,h,frame,len(fields))
        for field,kind,payload in fields:result+=struct.pack('<HBI',field,kind,len(payload))+payload
        return result
    def envelope(epoch, frame, records):
        payload=b''
        for index,generation,fields in records:
            body=snapshot(frame,fields)
            payload+=struct.pack('<III',index,generation,len(body))+body
        return struct.pack('<4sIHQQQHI',b'NEV1',7,1,h,epoch,frame,len(records),len(payload))+payload
    records=[(1,3,[(1,3,b'a')]),(7,2,[(1,3,b'b'),(999,3,b'\x00\xff')])]
    maximum=(1<<64)-1
    valid=[('tiny',envelope(9,11,records),9,11,2),('empty',envelope(1,1,[]),1,1,0),
           ('maximum',envelope(maximum,maximum,records),maximum,maximum,2)]
    for mode,wire,epoch,frame,count in valid:
        assert native(['--emit',mode])==wire,mode
        assert native(['--decode'],wire)==f'OK {epoch} {frame} {count}\n'.encode(),mode
    wire=valid[0][1]
    invalid=[wire[:n] for n in range(len(wire))]+[wire+b'\x00',b'\x00'*65537,
             envelope(0,11,records),envelope(9,0,records),envelope(9,11,records[::-1]),
             envelope(9,11,[records[0],records[0]]),
             envelope(9,11,[(1,0,records[0][2])]),
             envelope(9,11,[(1,3,[(1,2,b'a')])]),
             envelope(9,11,[(1,3,[(999,3,b'')])]),
             envelope(9,11,[(1,3,[(1,3,b'a'),(1,3,b'b')])])]
    for offset in [0,4,8,10,26,34,36,40,48,52,56,60,62,70,78,80,82]:
        bad=bytearray(wire);bad[offset]^=128;invalid.append(bytes(bad))
    for raw in invalid:assert native(['--decode'],raw)==b'REFUSED\n'
    print('NETWORK_ENTITY_VIEW_PROCESS independent_bytes=1 separate_process=1 schema_hash=1 '
          'canonical=1 fields=1 foreign=1 malformed=1 identities=1 uint64_max=1')


if __name__=='__main__':main()
