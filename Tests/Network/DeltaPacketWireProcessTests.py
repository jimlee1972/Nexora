"""Independent Python byte oracle against separately executed native encoder/decoder processes."""
import argparse
import struct
import subprocess


def require(ok, message):
    if not ok:
        raise AssertionError(message)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', required=True)
    args = parser.parse_args()

    def native(arguments, data=None):
        result = subprocess.run([args.exe, *arguments], input=data, capture_output=True, timeout=5)
        require(result.returncode == 0, 'native process failed: ' + result.stderr.decode(errors='replace'))
        return result.stdout

    # Reconstruct the specified FNV-1a schema byte stream independently of C++.
    schema_bytes = struct.pack('<IH', 0x10203040, 2)
    schema_bytes += struct.pack('<HBBBqqB', 1, 1, 1, 1, 0, 1000, 10)
    schema_bytes += struct.pack('<HBBB', 7, 3, 0, 0)
    schema_hash = 14695981039346656037
    for value in schema_bytes:
        schema_hash = ((schema_hash ^ value) * 1099511628211) & ((1 << 64) - 1)
    require(schema_hash == 0xa634de9a8a78180c, 'independent golden schema hash')

    def envelope(snapshot, baseline, payload):
        return struct.pack('<4sIHQQQI', b'NDP1', 0x10203040, 2, schema_hash,
                           snapshot, baseline, len(payload)) + payload

    def full(snapshot, foreign=False):
        fields = [(1, 1, b'\x0b'), (7, 3, b'a')]
        if foreign:
            fields.append((90, 3, b'\x00\xff'))
        value = struct.pack('<4sIHQQH', b'PRSN', 0x10203040, 2, schema_hash, snapshot, len(fields))
        for identity, wire, payload in fields:
            value += struct.pack('<HBI', identity, wire, len(payload)) + payload
        return b'NDLT\x01' + value

    delta = b'NDLT\x00' + struct.pack('<HBBI', 1, 1, 1, 1) + b'\x0b'
    require(delta == bytes.fromhex('4e444c540001000101010000000b'), 'independent legacy delta')
    valid = [('delta', envelope(101, 100, delta), 101, 100, 0, len(delta)),
             ('full', envelope(101, 0, full(101)), 101, 0, 1, len(full(101))),
             ('foreign', envelope(102, 0, full(102, True)), 102, 0, 1, len(full(102, True)))]
    for mode, raw, snapshot, baseline, is_full, length in valid:
        require(native(['--emit', mode]) == raw, 'independent encoder bytes: ' + mode)
        expected = f'OK {snapshot} {baseline} {is_full} {length}\n'.encode()
        require(native(['--decode'], raw) == expected, 'independent decoder bytes: ' + mode)

    small = valid[0][1]
    full_wire = valid[1][1]
    invalid = [full_wire[:n] for n in range(len(full_wire))]
    invalid += [small + b'\x00', b'\x00' * 65537, envelope(0, 100, delta),
                envelope(101, 0, delta), envelope(101, 101, delta),
                envelope(101, 100, full(101)), envelope(102, 0, full(101)),
                envelope(101, 0, b'NDLT\x02')]
    for source, offset in [(small, 0), (small, 4), (small, 8), (small, 10),
                           (small, 34), (small, 38), (small, 42), (small, 45),
                           (full_wire, 47), (full_wire, 51), (full_wire, 53),
                           (full_wire, 61), (full_wire, 71), (full_wire, 73), (full_wire, 77)]:
        changed = bytearray(source)
        changed[offset] ^= 128
        invalid.append(bytes(changed))
    for raw in invalid:
        require(native(['--decode'], raw) == b'REFUSED\n', 'independent malformed refusal')
    print('NETWORK_DELTA_PROCESS independent_bytes=1 separate_process=1 legacy=1 full=1 delta=1 foreign=1 malformed=1 identities=1')


if __name__ == '__main__':
    main()
