"""Use the bounded native two-peer harness; all snapshot stream assertions execute in the real peers."""
import argparse
from pathlib import Path
import subprocess
import sys

p=argparse.ArgumentParser();p.add_argument('--exe',required=True);p.add_argument('--secure',action='store_true');a=p.parse_args()
command=[sys.executable,str(Path(__file__).with_name('NativeProcessTests.py')),'--exe',a.exe]
if a.secure:command.append('--secure')
r=subprocess.run(command,timeout=40,check=False)
if r.returncode:sys.exit(r.returncode)
print('NETWORK_PEER_VIEW_STREAM_NATIVE_PROCESS udp='+str(int(not a.secure))+' dtls='+str(int(a.secure))+' peers2=1 duplex=1 acked_baseline=1 sparse=1 record_sparse=1 views=1 generations=1 app_ack_separate=1 owned=1 event=1 explicit_pump=1 known_only=1 owner_only=1 initial_only=1 acked_policy=1 quantized=1 scalar_decode=1 exact_int64=1 owned_policy=1 actual_cache=1 metadata_bounds=1 baseline_missing=1 full_request=1 recovery=1 abandon=1 late_ack=1 epoch2=1 backpressure=1 old_epoch=1')
