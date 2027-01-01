"""Real two-process UDP/DTLS handshake and payload exchange; secrets travel only over stdin."""
import argparse
import concurrent.futures
import secrets
import subprocess
import sys

parser = argparse.ArgumentParser()
parser.add_argument("--exe", required=True)
parser.add_argument("--secure", action="store_true")
args = parser.parse_args()
mode = "dtls" if args.secure else "plain"
processes = []
pool = concurrent.futures.ThreadPoolExecutor(max_workers=2)
try:
    for role in ("server", "client"):
        processes.append(subprocess.Popen(
            [args.exe, "--peer", role, mode], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, text=True, bufsize=1))
    # Bound readiness reads and child execution; a broken child cannot hang CTest.
    futures = [pool.submit(p.stdout.readline) for p in processes]
    ports = [f.result(timeout=10).strip() for f in futures]
    if args.secure and not all(ports):
        for p in processes:
            if p.poll() is None:
                p.terminate()
        if any(p.wait(timeout=5) == 77 for p in processes):
            sys.exit(77)
    assert all(port.isdecimal() and 0 < int(port) <= 65535 for port in ports), "missing bound port"
    key = secrets.token_hex(32)
    for index, process in enumerate(processes):
        process.stdin.write(f"{ports[1 - index]} {key}\n")
        process.stdin.flush()
        process.stdin.close()
    # Cover handshake, the bounded secure duplex exchange and final control drain.
    deadline = 32 if args.secure else 12
    futures = [pool.submit(p.wait, deadline) for p in processes]
    codes = [f.result(timeout=deadline + 3) for f in futures]
    # Error text is static in the child; the PSK is never included in assertions or output.
    assert codes == [0, 0], [p.stderr.read() for p in processes]
    assert all(p.stdout.read().strip() == "OK" for p in processes), "missing process completion"
finally:
    for process in processes:
        if process.poll() is None:
            process.kill()
        process.wait(timeout=5)
    pool.shutdown(wait=True, cancel_futures=True)
    for process in processes:
        for stream in (process.stdin, process.stdout, process.stderr):
            if stream and not stream.closed:
                stream.close()
