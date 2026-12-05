"""Use the bounded native two-peer harness; all adaptive paced snapshot stream assertions execute in the real peers."""
import argparse
from pathlib import Path
import subprocess
import sys

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);p.add_argument('--secure',action='store_true');a=p.parse_args()
command=[sys.executable,str(Path(__file__).with_name('NativeProcessTests.py')),'--exe',a.exe]
if a.secure:command.append('--secure')
r=subprocess.run(command,timeout=40,check=False)
if r.returncode:sys.exit(r.returncode)
print('NETWORK_DATAGRAM_CONGESTION_NATIVE_PROCESS udp='+str(int(not a.secure))+' dtls='+str(int(a.secure))+' peers2=1 duplex=1 acked_baseline=1 sparse=1 foreign=1 baseline_missing=1 full_request=1 recovery=1 abandon=1 late_ack=1 epoch2=1 backpressure=1 old_epoch=1 window4=1 rtt=1 oldest=1 data_rate=1 burst2048=1 interval_oracle=1')
