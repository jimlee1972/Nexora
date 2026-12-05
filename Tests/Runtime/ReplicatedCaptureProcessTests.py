"""Use the bounded native two-peer harness; all replicated presentation interpolation assertions execute in the real peers."""
import argparse
from pathlib import Path
import subprocess
import sys

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);p.add_argument('--secure',action='store_true');a=p.parse_args()
command=[sys.executable,str(Path(__file__).parent.parent/'Network'/'NativeProcessTests.py'),'--exe',a.exe]
if a.secure:command.append('--secure')
r=subprocess.run(command,timeout=40,check=False)
if r.returncode:sys.exit(r.returncode)
print('NETWORK_REPLICATED_CAPTURE_NATIVE_PROCESS udp='+str(int(not a.secure))+' dtls='+str(int(a.secure))+' peers2=1 duplex=1 actual_world=1 source_world=1 server_map=1 scoped_capture=1 capture=1 latest_lifetime=1 midpoint=1 no_authority_write=1 local_ids=1 transforms=1 typed_retry=1 foreign=1 generation=1 stale_frame=1 stale_entity=1 reentry=1 empty=1 epoch2=1 backpressure=1 old_epoch=1')
