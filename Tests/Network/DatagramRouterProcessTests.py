"""Two real four-process shared-port UDP/DTLS exchanges; PSKs are stdin-only."""
import argparse
import concurrent.futures
import secrets
import subprocess
import sys

p = argparse.ArgumentParser()
p.add_argument('--exe', required=True)
a = p.parse_args()
for mode in ['plain', 'dtls']:
    processes = []
    pool = concurrent.futures.ThreadPoolExecutor(max_workers=4)
    try:
        processes.append(subprocess.Popen([a.exe, '--host', mode], stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1))
        for index in range(3):
            processes.append(subprocess.Popen([a.exe, '--client', mode, str(index)],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             text=True, bufsize=1))
        assert len({v.pid for v in processes}) == 4, 'independent host/client process identities'
        ready = [pool.submit(v.stdout.readline) for v in processes]
        ports = [f.result(timeout=10).strip() for f in ready]
        if mode == 'dtls' and not all(ports):
            for v in processes:
                if v.poll() is None:
                    v.terminate()
            if any(v.wait(timeout=5) == 77 for v in processes):
                sys.exit(77)
        assert all(v.isdecimal() and 0 < int(v) <= 65535 for v in ports), 'actual ephemeral process ports'
        assert len(set(ports)) == 4, 'one host port and three distinct client ports'
        keys = [secrets.token_hex(32) for _ in range(3)]
        for index in range(3):
            processes[0].stdin.write(f'{ports[index + 1]} {keys[index]}\n')
        processes[0].stdin.flush()
        processes[0].stdin.close()
        for index in range(3):
            process = processes[index + 1]
            process.stdin.write(f'{ports[0]} {keys[index]}\n')
            process.stdin.flush()
            process.stdin.close()
        done = [pool.submit(v.wait, 15) for v in processes]
        codes = [f.result(timeout=18) for f in done]
        assert codes == [0, 0, 0, 0], [v.stderr.read() for v in processes]
        outputs = [v.stdout.read().strip() for v in processes]
        expected = f'ROUTER_PROCESS_HOST peers=3 one_port=1 secure={int(mode == "dtls")}\nOK'
        assert outputs[0] == expected and outputs[1:] == ['OK', 'OK', 'OK'], 'actual shared-port peer completion'
        print('DATAGRAM_ROUTER_PROCESS_PHASE mode=' + mode + ' processes=4 clients=3 one_port=1 maximum_echo=1 disconnect=1')
    finally:
        for process in processes:
            if process.poll() is None:
                process.kill()
            process.wait(timeout=5)
        pool.shutdown(wait=True, cancel_futures=True)
        for process in processes:
            for stream in [process.stdin, process.stdout, process.stderr]:
                if stream and not stream.closed:
                    stream.close()
print('DATAGRAM_ROUTER_PROCESS phases=2 clients=6 process_instances=8 one_port=1 actual_udp=1 actual_dtls=1 stdin_keys=1')
