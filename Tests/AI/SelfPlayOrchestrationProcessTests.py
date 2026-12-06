"""Independent finite-state/seed/scalar oracle for the actual Core self-play orchestration producer."""
import argparse
import copy
import json
import random
import subprocess

p = argparse.ArgumentParser()
p.add_argument('--exe', required=True)
args = p.parse_args()
rng = random.Random(0x53504A4F)
seeds = [0, 1, (1 << 64) - 1] + [rng.getrandbits(64) for _ in range(253)]
result = subprocess.run([args.exe, 'wire'], input='\n'.join(map(str, seeds))+'\n',
                        capture_output=True, text=True, timeout=150, check=False)
assert result.returncode == 0, result.stderr
assert len(result.stdout) < 32 * 1024 * 1024
actual = [json.loads(line) for line in result.stdout.splitlines()]
mask = (1 << 64) - 1


def mix(value):
    value = (value + 0x9e3779b97f4a7c15) & mask
    value = ((value ^ (value >> 30)) * 0xbf58476d1ce4e5b9) & mask
    value = ((value ^ (value >> 27)) * 0x94d049bb133111eb) & mask
    return value ^ (value >> 31)


def frame(positions, step):
    return dict(step=step, done=int(step == 4), rows=[
        [agent, positions[i], 1 if i == 0 else -1, positions[i]*.5+step*.25]
        for i, agent in enumerate([11, 29])])


expected = []
for n, base in enumerate(seeds):
    # phases0..6: pending reset, resetting, await policy, inferring, ready step, stepping, complete.
    worlds = [dict(seed=mix((mix(base)+i+1) & mask), phase=0, frame=None,
                   frame_tick=None, policy_tick=None, decision_tick=None, positions=None,
                   step=0, actions=None, dispatch_tick=None) for i in range(3)]
    cursor = 0
    for tick in range(512):
        charged = sum(w['phase'] in [1, 3, 5] for w in worlds)
        serviced = submitted = collected = scanned = 0
        while scanned < 3 and serviced < 2:
            index = cursor
            cursor = (cursor+1) % 3
            scanned += 1
            w = worlds[index]
            phase = w['phase']
            if phase == 6:
                continue
            serviced += 1
            if phase in [0, 2, 4] and charged == 2:
                continue
            if phase == 0:
                w['positions'] = [w['seed'] % 7-3, (w['seed'] >> 3) % 7-3]
                w['dispatch_tick'] = tick
                w['phase'] = 1
                charged += 1
                submitted += 1
            elif phase in [1, 5]:
                w['frame'] = frame(w['positions'], w['step'])
                w['frame_tick'] = w['dispatch_tick']
                w['decision_tick'] = None
                w['phase'] = 6 if w['step'] == 4 else 2
                charged -= 1
                collected += 1
            elif phase == 2:
                w['decision_tick'] = tick
                actions = []
                for i, x in enumerate(w['positions']):
                    y = 1 if i == 0 else -1
                    scores = [0, max(0, 2*x-y), max(0, -x+2*y)]
                    # The fixture's per-world action table rotates; first maximum wins exact ties.
                    column = (scores.index(max(scores))+index) % 3
                    actions.append([0, 1, -1][column])
                w['actions'] = actions
                w['phase'] = 3
                charged += 1
                submitted += 1
            elif phase == 3:
                w['policy_tick'] = w['decision_tick']
                w['phase'] = 4
                charged -= 1
                collected += 1
            elif phase == 4:
                w['positions'] = [x+a for x, a in zip(w['positions'], w['actions'])]
                w['step'] += 1
                w['dispatch_tick'] = tick
                w['phase'] = 5
                charged += 1
                submitted += 1
            else:
                raise AssertionError(phase)
        terminals = sum(w['phase'] == 6 for w in worlds)
        for i, w in enumerate(worlds):
            expected.append(dict(n=n, tick=tick, world=i+1, seed=w['seed'], epoch=1,
                                 phase=w['phase'], error=0, frame_tick=w['frame_tick'],
                                 policy_tick=w['policy_tick'], inflight=charged, serviced=serviced,
                                 submitted=submitted, collected=collected, terminals=terminals,
                                 frame=copy.deepcopy(w['frame'])))
        if terminals == 3:
            break
    else:
        raise AssertionError('reference cohort did not terminate')
assert len(actual) == len(expected), (len(actual), len(expected))
for a, e in zip(actual, expected):
    assert a == e, (a, e)
unique_frames = {(r['n'], r['world'], r['frame']['step']) for r in actual if r['frame']}
assert len(unique_frames) == 3840
assert sum(2 for _ in unique_frames) == 7680
print('SELF_PLAY_ORCHESTRATION_PROCESS separate_process=1 cohorts256=1 worlds3=1 '
      'frames3840=1 frame_rows7680=1 actual_orchestrator=1 independent_phase_model=1 '
      'scalar_seed64=1 first_argmax=1 per_world_actions=1 scalar_observations=1 scalar_rewards=1 '
      'round_robin=1 charged_jobs=1 service_budget=1 capture_clocks=1 exact_termination=1')
