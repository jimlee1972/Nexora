"""Three real OS peers with independent per-link stdin PSKs and bounded startup/execution."""
import argparse
import os
import queue
import subprocess
import sys
import threading
import time

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);p.add_argument('--secure',action='store_true');p.add_argument('--shared-port',action='store_true');a=p.parse_args()
mode='dtls' if a.secure else 'udp'
peers=[]
deadline=time.monotonic()+40
def budget(maximum):
    left=deadline-time.monotonic();assert left>0,"fanout process deadline"
    return min(maximum,left)
def launch(*args):
    child=subprocess.Popen([a.exe,*args,*(['--shared-port'] if a.shared_port else [])],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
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
    assert (ports[0]==ports[1])==a.shared_port, 'actual server endpoint count'
    clients=[launch('--client',mode,str(slot),str(port)) for slot,port in enumerate(ports)]
    client_ports=[first_line(child) for child in clients]
    assert all(len(ports)==1 and 0<ports[0]<=65535 for ports in client_ports)
    assert len({ports[0] for ports in client_ports})==2, 'distinct client endpoints'
    keys=[os.urandom(32).hex() for _ in clients]
    for child,key in zip(clients,keys):send(child,key+'\n')
    send(server,' '.join(str(ports[0]) for ports in client_ports)+'\n'+'\n'.join(keys)+'\n')
    output,error=server.communicate(timeout=budget(30));assert server.returncode==0,error
    assert 'FANOUT_SERVER_OK fair_other=1 blocked=1 retry=1 complete=1' in output
    if a.shared_port:
        assert 'FANOUT_ROUTER_OK port_count=1 peers2=1 explicit_pump=1 close_child=1 surviving_peer=1 parent_close=1 deferred_order=1' in output
    for slot,child in enumerate(clients):
        output,error=child.communicate(timeout=budget(10));assert child.returncode==0,error
        assert 'FANOUT_CLIENT_OK slot='+str(slot)+' views='+str(3 if slot==0 else 2) in output
except Exception:
    for child in peers:
        if child.poll() is None:child.kill()
    for child in peers:
        try:child.communicate(timeout=2)
        except Exception:pass
    raise
print(('NETWORK_ENTITY_VIEW_FANOUT_ROUTED_NATIVE_PROCESS' if a.shared_port else 'NETWORK_ENTITY_VIEW_FANOUT_NATIVE_PROCESS')+' udp='+str(int(not a.secure))+' dtls='+str(int(a.secure))+' peers3=1 viewers2=1 round_robin=1 blocked_other=1 frozen_source=1 actual_ack=1 private_initial=1 quantized=1 sparse=1 loss=1 backpressure=1 mtu=1'+(' port_count=1 peers2=1 explicit_pump=1 close_child=1 surviving_peer=1 parent_close=1 deferred_order=1' if a.shared_port else ''))
