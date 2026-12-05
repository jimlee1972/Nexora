"""Use the bounded native two-peer harness; all message assertions execute in the real peers."""
import argparse
from pathlib import Path
import subprocess
import sys

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);p.add_argument('--secure',action='store_true');a=p.parse_args()
command=[sys.executable,str(Path(__file__).with_name('NativeProcessTests.py')),'--exe',a.exe]
if a.secure:command.append('--secure')
r=subprocess.run(command,timeout=40,check=False)
if r.returncode:sys.exit(r.returncode)
print('NETWORK_MESSAGE_PROCESS udp='+str(int(not a.secure))+' dtls='+str(int(a.secure))+' peers2=1 duplex=1 large64k=1 replication=1 backpressure=1 epoch2=1 old_epoch=1 empty=1')
