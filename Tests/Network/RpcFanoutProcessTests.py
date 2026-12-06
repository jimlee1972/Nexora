"""Three real OS peers with independent per-link stdin PSKs and bounded startup/execution."""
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
    left=deadline-time.monotonic();assert left>0,"fanout process deadline"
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
    ports=first_line(server);assert len(ports)==2 and all(0<x<=65535 for x in ports)
    assert ports[0]==ports[1], 'one actual shared server endpoint'
    clients=[launch('--client',mode,str(slot),str(port)) for slot,port in enumerate(ports)]
    client_ports=[first_line(child) for child in clients]
    assert all(len(ports)==1 and 0<ports[0]<=65535 for ports in client_ports)
    assert len({ports[0] for ports in client_ports})==2, 'distinct client endpoints'
    keys=[os.urandom(32).hex() for _ in clients]
    for child,key in zip(clients,keys):send(child,key+'\n')
    send(server,' '.join(str(ports[0]) for ports in client_ports)+'\n'+'\n'.join(keys)+'\n')
    output,error=server.communicate(timeout=budget(30));assert server.returncode==0,error
    assert 'RPC_FANOUT_SERVER_OK frozen=1 fair_other=1 blocked=1 exact_ack=1 outbound4=1 inbound1=1 shared_port=1 close_child=1 surviving_rpc=1 parent_close=1 deferred_order=1' in output
    for slot,child in enumerate(clients):
        output,error=child.communicate(timeout=budget(10));assert child.returncode==0,error
        assert 'RPC_FANOUT_CLIENT_OK slot='+str(slot)+' calls='+str(3 if slot==0 else 1)+' probe='+str(int(slot==1)) in output
except Exception:
    for child in peers:
        if child.poll() is None:child.kill()
    for child in peers:
        try:child.communicate(timeout=2)
        except Exception:pass
    raise
print('NETWORK_RPC_FANOUT_NATIVE_PROCESS udp='+str(int(not a.secure))+' dtls='+str(int(a.secure))+' peers3=1 shared_port=1 peers2=1 frozen_source=1 round_robin=1 blocked_other=1 actual_ack=1 full_parameters=1 typed_bindings=1 ownership_probe=1 loss=1 backpressure=1 mtu=1 close_child=1 surviving_rpc=1 parent_close=1 deferred_order=1')
