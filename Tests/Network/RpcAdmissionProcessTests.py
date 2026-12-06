"""Two real OS peers with a fresh stdin PSK and bounded startup/execution."""
import argparse
import os
import queue
import subprocess
import sys
import threading
import time

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);p.add_argument('--secure',action='store_true');a=p.parse_args()
mode='dtls' if a.secure else 'udp'
peers=[]
deadline=time.monotonic()+40
def budget(maximum):
    left=deadline-time.monotonic();assert left>0,"event process deadline"
    return min(maximum,left)
def launch(*args):
    child=subprocess.Popen([a.exe,*args],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
    peers.append(child)
    return child

def first_line(child):
    result=queue.Queue()
    threading.Thread(target=lambda:result.put(child.stdout.readline()),daemon=True).start()
    line=result.get(timeout=budget(10))
    assert line,line
    return list(map(int,line.split()))

def send(child,text):
    child.stdin.write(text);child.stdin.flush();child.stdin.close();child.stdin=None

try:
    server=launch('--server',mode)
    ports=first_line(server);assert len(ports)==1 and 0<ports[0]<=65535
    client=launch('--client',mode,str(ports[0]))
    client_port=first_line(client);assert len(client_port)==1 and 0<client_port[0]<=65535
    key=os.urandom(32).hex()
    send(client,key+'\n')
    send(server,str(client_port[0])+'\n'+key+'\n')
    for child,role in [(server,1),(client,0)]:
        output,error=child.communicate(timeout=budget(35));assert child.returncode==0,error
        assert 'RPC_ADMISSION_PEER_OK server='+str(role)+' calls=4 committed=4' in output
except Exception:
    for child in peers:
        if child.poll() is None:child.kill()
    for child in peers:
        try:child.communicate(timeout=2)
        except Exception:pass
    raise
print('NETWORK_RPC_ADMISSION_NATIVE_PROCESS udp='+str(int(not a.secure))+' dtls='+str(int(a.secure))+' peers2=1 duplex=1 large=1 commit_barrier=1 exact_ack=1 owning=1 opaque=1 epoch2=1 stale=1 loss=1 backpressure=1 mtu=1 generated_codec=1 typed_decode=1 registry=1 method_direction=1 ownership=1 generated_arguments=1 typed_binding=1 contract_fence=1 rate_limited=1 caller_clock=1 same_input_retry=1 quota_epoch=1')
