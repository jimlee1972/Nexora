"""Exact independent integer geometry and candidate-cursor references across a native process."""
import argparse
import json
import subprocess


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', required=True)
    args = parser.parse_args()
    entities = [dict(identity=[i,1+i%3], position=[i*37%301-150,i*19%201-100,i*11%101-50],
                     zone=i%3,team=i%4,owner=1+i%5) for i in range(257)]
    entities += [dict(identity=[300,1],position=[-10**9]*3,zone=0,team=0,owner=0),
                 dict(identity=[301,1],position=[10**9,-10**9,-10**9],zone=0,team=0,owner=0),
                 dict(identity=[302,1],position=[10**9]*3,zone=0,team=0,owner=0)]
    viewers = {
        1: dict(position=[0,0,0],radius=90,zone=1,team=None,owned=True,subscriptions=[[2,3],[3,1],[40,2]]),
        2: dict(position=[15,-20,10],radius=80,zone=None,team=2,owned=False,subscriptions=[[2,3],[6,1],[7,2]]),
        3: dict(position=[-10**9]*3,radius=2*10**9,zone=None,team=None,owned=False,subscriptions=[]),
    }

    def matches(entity, viewer, connection):
        if viewer['zone'] is not None and entity['zone'] != viewer['zone']:
            return False
        if viewer['team'] is not None and entity['team'] != viewer['team']:
            return False
        if entity['identity'] in viewer['subscriptions'] or (viewer['owned'] and entity['owner'] == connection):
            return True
        return sum((a-b)**2 for a,b in zip(entity['position'],viewer['position'])) <= viewer['radius']**2

    assert sum((a-b)**2 for a,b in zip(entities[-1]['position'],viewers[3]['position'])) > (1 << 63)-1
    for budget in [1,7,64,(1 << 64)-1]:
        result = subprocess.run([args.exe,'--grid',str(budget)],text=True,capture_output=True,timeout=5)
        assert result.returncode == 0, result.stderr
        actual = json.loads(result.stdout)
        expected = {}
        for connection, viewer in viewers.items():
            rows = []
            step = min(budget,64)
            for start in range(0,len(entities),step):
                end = min(start+step,len(entities))
                ids = [e['identity'] for e in entities[start:end] if matches(e,viewer,connection)]
                rows.append([start,end,int(end==len(entities)),ids])
            expected[str(connection)] = rows
        assert actual == expected, (budget,actual,expected)
    print('NETWORK_INTEREST_SNAPSHOT_PROCESS independent=1 separate_process=1 bigint=1 '
          'distance=1 gates=1 subscriptions=1 ownership=1 cursor=1 work64=1 canonical=1')


if __name__ == '__main__':
    main()
