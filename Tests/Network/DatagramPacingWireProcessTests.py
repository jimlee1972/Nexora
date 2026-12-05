"""Independent Python integer arrival-envelope and exact schedule references."""
import argparse
import json
import subprocess


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', required=True)
    args = parser.parse_args()

    def native(arguments):
        result = subprocess.run([args.exe, *arguments], capture_output=True, text=True, timeout=5)
        assert result.returncode == 0, result.stderr
        return result.stdout

    maximum = (1 << 64) - 1
    expected = {
        'fractional': (3, 1024, [[0, 1024, 1], [9334, 28, 2], [18667, 28, 3], [28000, 28, 4]]),
        'burst': (1024, 2048, [[0, 1024, 1], [0, 1024, 2], [1000, 1024, 3], [2000, 1024, 4]]),
        'blocked': (1024, 1024, [[1, 1024, 1], [1001, 1024, 2]]),
        'idle': (1024, 1024, [[0, 1024, 1], [1000000, 1024, 2], [1001000, 1024, 3], [1002000, 1024, 4]]),
        'maximum': (1024, 1024, [[0, 1024, 1], [maximum, 1024, 2]]),
    }
    for mode, (rate, burst, events) in expected.items():
        actual = json.loads(native(['--emit-schedule', mode]))
        assert actual == {'rate': rate, 'burst': burst, 'events': events}, mode
        # Every interval obeys burst + elapsed*rate. Python integers intentionally exceed uint64
        # for the terminal-clock schedule, independently checking the native saturation result.
        for first in range(len(events)):
            total = 0
            for last in range(first, len(events)):
                total += events[last][1]
                elapsed = events[last][0] - events[first][0]
                assert total <= burst + elapsed * rate // 1000, (mode, first, last)
    valid = [(0, 0), (1, 1024), (16777216, 1048576), (3, 2048)]
    invalid = [(0, 1024), (1, 0), (1, 1023), (1, 1048577), (16777217, 1024),
               (maximum, 1024), (1, maximum), (0, maximum)]
    for rate, burst in valid + invalid:
        assert native(['--accept-options', str(rate), str(burst)]) == ('VALID\n' if (rate, burst) in valid else 'REFUSED\n')
    print('NETWORK_DATAGRAM_PACING_PROCESS independent_schedule=1 separate_process=1 bigint=1 fractional=1 blocked=1 idle=1 uint64_max=1 bounds=1')


if __name__ == '__main__':
    main()
