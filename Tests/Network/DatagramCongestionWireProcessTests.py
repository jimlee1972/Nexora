"""Independent exact wire timelines and rational fixed-point RTT references across processes."""
import argparse
from fractions import Fraction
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

    # State: time,window,threshold,flight,queue,RTO,SRTT*8,RTTVAR*8,samples,ACKs,
    # retransmits,timeouts,oldest,scheduled interval,peak flight,peak window.
    expected = {
        'rtt': {
            'states': [
                [0,2,4,2,3,100,0,0,0,0,0,0,1,100,2,2],
                [40,3,4,2,2,120,320,160,1,1,0,0,2,120,2,3],
                [80,4,4,1,1,145,360,200,2,2,0,0,3,145,2,4],
                [120,4,4,0,0,160,395,220,3,3,0,0,0,0,2,4],
                [120,4,4,4,4,160,395,220,3,3,0,0,4,160,4,4],
                [130,5,4,0,0,152,263,238,7,7,0,0,0,0,4,5],
            ],
            'events': [[0,1,28],[0,2,28],[40,3,28],*[ [120,n,28] for n in range(4,8)]],
        },
        'karn': {
            'states': [
                [0,4,8,4,4,100,0,0,0,0,0,0,1,100,4,4],
                [40,5,8,3,3,120,320,160,1,1,0,0,1,100,4,5],
                [99,5,8,3,3,120,320,160,1,1,0,0,1,100,4,5],
                [100,1,2,3,3,240,320,160,1,1,1,1,1,240,4,5],
                [110,1,2,2,2,240,320,160,1,2,1,1,3,240,4,5],
                [110,1,2,2,3,240,320,160,1,2,1,1,3,240,4,5],
                [349,1,2,2,3,240,320,160,1,2,1,1,3,240,4,5],
                [350,1,2,2,3,480,320,160,1,2,2,2,3,480,4,5],
                [360,1,2,1,1,460,640,760,2,4,2,2,5,460,4,5],
                [370,2,2,0,0,427,570,710,3,5,2,2,0,0,4,5],
            ],
            'events': [[0,n,28] for n in range(1,5)]+[[100,1,28],[350,3,28],[360,5,28]],
        },
    }
    maximum = (1 << 64) - 1
    expected['maximum'] = {
        'states': [
            [0,1,2,1,1,100,0,0,0,0,0,0,1,100,1,1],
            [maximum,2,2,0,0,60000,480000,240000,1,1,0,0,0,0,1,2],
            [maximum,2,2,1,1,60000,480000,240000,1,1,0,0,2,60000,1,2],
            [maximum,2,2,0,0,60000,420001,299998,2,2,0,0,0,0,1,2],
        ],
        'events': [[0,1,28],[maximum,2,28]],
    }
    times = [0,9,10,10,29,30,69,70,149,150,229,230,231]
    retries = [0,0,1,1,1,2,2,3,3,4,4,5,5]
    expected['backoff'] = {'states': [], 'events': [[t,1,28] for t in [0,10,30,70,150,230]]}
    for time, retry in zip(times, retries):
        rto = min(80, 10 * 2 ** retry)
        final = time == 231
        expected['backoff']['states'].append(
            [time,1,2,int(not final),int(not final),rto,0,0,0,int(final),retry,retry,
             int(not final),0 if final else rto,1,1])
    for mode, reference in expected.items():
        actual = json.loads(native(['--emit-trace', mode]))
        assert actual == reference, (mode, actual, reference)

    # Fractions describe the EWMA weights independently of the C++ integer expressions;
    # explicit floors define the exposed eighth-millisecond precision after every update.
    def estimator(samples, cap):
        mean = variance = None
        output = []
        for elapsed in samples:
            sample = min(cap, max(1, elapsed)) * 8
            if mean is None:
                mean, variance = sample, sample // 2
            else:
                variance = int(Fraction(3,4)*variance + Fraction(1,4)*abs(mean-sample))
                mean = int(Fraction(7,8)*mean + Fraction(1,8)*sample)
            rto = min(cap, (mean + max(8, 4*variance) + 7) // 8)
            output.append((mean, variance, rto))
        return output
    assert estimator([40,80,80,10,10,10,10],1000)[-1] == (263,238,152)
    assert estimator([40,360,10],1000) == [(320,160,120),(640,760,460),(570,710,427)]
    assert estimator([maximum,0],60000) == [(480000,240000,60000),(420001,299998,60000)]
    assert estimator([0]*8,60000)[-1] == (8,0,2)
    valid = [(1,2,2,1,1,1),(64,64,64,1,60000,60000),(2,8,4,10,1000,100)]
    invalid = [(0,8,4,10,1000,100),(9,8,4,10,1000,100),(1,1,2,1,100,10),
               (1,65,2,1,100,10),(1,8,1,1,100,10),(1,8,9,1,100,10),
               (1,8,2,0,100,10),(1,8,2,101,100,10),(1,8,2,1,60001,10),
               (1,8,2,10,100,9),(1,8,2,10,100,101),
               (maximum,8,2,1,100,10),(1,8,2,1,maximum,10)]
    for controls in valid + invalid:
        assert native(['--accept-controls', *map(str, controls)]) == (
            'VALID\n' if controls in valid else 'REFUSED\n'), controls
    print('NETWORK_DATAGRAM_CONGESTION_PROCESS independent_trace=1 separate_process=1 rational=1 '
          'bigint=1 rtt=1 karn=1 selective_ack=1 backoff=1 recovery=1 uint64_max=1 bounds=1')


if __name__ == '__main__':
    main()
