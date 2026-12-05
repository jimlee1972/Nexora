"""Independent fixed control bytes against real separately executed stream owners."""
import argparse
import struct
import subprocess


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', required=True)
    args = parser.parse_args()

    def native(arguments, data=None):
        result = subprocess.run([args.exe, *arguments], input=data, capture_output=True, timeout=5)
        assert result.returncode == 0, result.stderr.decode(errors='replace')
        return result.stdout

    def wire(request, identity):
        return (b'NRR1' if request else b'NRA1') + struct.pack('<Q', identity)

    assert native(['--emit-control', 'ack']) == wire(False, 1)
    assert native(['--emit-control', 'request']) == wire(True, 3)
    for identity in range(1, 9):
        assert native(['--consume-control'], wire(False, identity)) == f'ACK {identity} {8-identity} 0\n'.encode()
        assert native(['--consume-control'], wire(True, identity)) == b'REQUEST 0 8 1\n'
        for request in (False, True):
            assert native(['--consume-control', 'retired'], wire(request, identity)) == b'IGNORED 0 0 1\n'
    malformed = [wire(False, 0), wire(False, 9), wire(True, 0), wire(True, (1 << 64) - 1)]
    valid = wire(False, 1)
    malformed += [valid[:n] for n in range(12)] + [valid + b'\x00', b'XXXX' + valid[4:]]
    for raw in malformed:
        assert native(['--consume-control'], raw) == b'REFUSED 0 8 1\n'
    print('NETWORK_SNAPSHOT_STREAM_PROCESS independent_bytes=1 separate_process=1 actual_owner=1 ack=1 request=1 pending8=1 retired=1 malformed=1')


if __name__ == '__main__':
    main()
