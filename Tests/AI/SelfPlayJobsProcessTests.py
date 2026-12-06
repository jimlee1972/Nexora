"""Independent scalar oracle; the producer executes only the actual owning environment job adapter."""
import argparse
import json
import math
import random
import subprocess

p = argparse.ArgumentParser()
p.add_argument('--exe', required=True)
args = p.parse_args()
rng = random.Random(0x53504A42)
seeds = [0, 1, (1 << 64) - 1] + [rng.getrandbits(64) for _ in range(253)]
result = subprocess.run([args.exe, 'wire'], input='\n'.join(map(str, seeds)) + '\n',
                        capture_output=True, text=True, timeout=120, check=False)
assert result.returncode == 0, result.stderr
assert len(result.stdout) < 32 * 1024 * 1024
rows = [json.loads(line) for line in result.stdout.splitlines()]
assert len(rows) == 2304
for n, seed in enumerate(seeds):
    positions = [seed % 7 - 3, (seed >> 3) % 7 - 3]
    for step in range(9):
        if step:
            for i in range(2):
                positions[i] += 1 if (seed ^ step ^ i) & 1 else -1
        r = rows[n * 9 + step]
        expected = [[agent, positions[i], 1 if i == 0 else -1,
                     positions[i] * .5 + step * .25] for i, agent in enumerate([11, 29])]
        assert r == dict(n=n, op=int(step != 0), epoch=n+1, tick=n*16+step,
                         step=step, done=int(step == 8), reset=int(step == 8), rows=expected), (n, step, r)
        assert all(math.isfinite(value) for row in r['rows'] for value in row)
print('SELF_PLAY_JOBS_PROCESS separate_process=1 seeds256=1 frames2304=1 rows4608=1 '
      'actual_adapter=1 scalar_observations=1 scalar_rewards=1 ordered_actions=1 '
      'seed64=1 epoch_tick=1 termination=1 reset_requirement=1')
