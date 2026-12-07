"""Independent complete triangle-edge topology oracle for an actual native batch producer."""
import argparse
from collections import deque
import copy
import json
import math
import struct
import subprocess

p = argparse.ArgumentParser()
p.add_argument('--exe', required=True)
args = p.parse_args()
mask = (1 << 64)-1
seeds = [0, 1, mask, 2] + [n*7919 for n in range(4,128)]


def bits(value):
    return str(struct.unpack('<Q', struct.pack('<d', value))[0])


def geometry(seed):
    return float(seed % 17-8), float((seed >> 8) % 13-6), float(1 << (seed % 4)), float(seed % 5)*.125


def tile(g, identity, revision, left, right, invalid=False):
    x, z, scale, y = g
    return dict(id=identity, revision=revision,
                vertices=[(x+scale*left, y, z), (x+scale*right, y, z),
                          (x+scale*right, y, z+scale), (x+scale*left, y, z+scale)],
                triangles=[(0,2,1) if invalid else (0,1,2), (0,2,3)])


def topology(tiles):
    edges, faces = {}, {}
    for identity, t in sorted(tiles.items()):
        for index, indices in enumerate(t['triangles'], 1):
            points = [t['vertices'][i] for i in indices]
            node = (identity << 10) | index
            centre = [(points[0][i]+points[1][i]+points[2][i])/3 for i in range(3)]
            faces[node] = dict(region=identity, centre=centre, neighbours=[], points=points)
            for a, b in zip(points, points[1:]+points[:1]):
                key = tuple(sorted((a,b)))
                old = edges.setdefault(key, [])
                assert len(old) < 2
                old.append(node)
    for incident in edges.values():
        if len(incident) == 2:
            a, b = incident
            faces[a]['neighbours'].append(b)
            faces[b]['neighbours'].append(a)
    for face in faces.values():
        face['neighbours'].sort()
    return faces


def locate(faces, point):
    def area(a,b,c):
        return (b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0])
    candidates = []
    for node, f in faces.items():
        a,b,c = f['points']
        determinant = area(a,b,c)
        wa, wb = area(point,b,c)/determinant, area(point,c,a)/determinant
        wc = 1-wa-wb
        if min(wa,wb,wc) < -1e-12:
            continue
        height = wa*a[1]+wb*b[1]+wc*c[1]
        distance = abs(height-point[1])
        if distance <= .5:
            candidates.append((distance,node))
    return min(candidates)[1] if candidates else None


def path(faces, start, goal):
    a, b = locate(faces,start), locate(faces,goal)
    if a is None or b is None:
        return None
    queue = deque([a])
    previous = {a:None}
    while queue:
        node = queue.popleft()
        if node == b:
            result = []
            while node is not None:
                result.append(node)
                node = previous[node]
            return result[::-1]
        for neighbour in faces[node]['neighbours']:
            if neighbour not in previous:
                previous[neighbour] = node
                queue.append(neighbour)
    return None


expected = []
for n, seed in enumerate(seeds):
    g = geometry(seed)
    def t(identity, revision, left, right, invalid=False):
        return tile(g,identity,revision,left,right,invalid)
    first = [t(1,1,0,1),t(2,1,1,3)]
    if seed & 1:
        first.reverse()
    operations = [
        (first, [], True),
        ([t(1,2,0,2),t(2,2,2,3)], [], True),
        ([t(1,2,0,2)], [], False),
        ([], [2], True),
        ([t(3,1,2,3)], [], True),
        ([t(1,3,0,2),t(1,4,0,2)], [], False),
        ([t(4,1,0,2),t(5,1,2,3)], [1,3], True),
        ([t(4,mask-1,0,2),t(5,mask-1,2,3)], [], True),
        ([t(4,mask,0,2)], [], True),
        ([t(4,1,0,2)], [], False),
        ([t(6,1,0,2),t(7,1,2,3)], [4,5], True),
        ([], [], False),
        ([], [8], False),
        ([t(6,2,0,2,True)], [], False),
        ([t(6,3,0,1.5),t(7,2,1.5,3)], [], True),
        ([], [6,7], True),
    ]
    resident, generation = {}, 1
    x,z,scale,y = g
    start, goal = (x+scale*.25,y+.125,z+scale*.75), (x+scale*2.75,y+.125,z+scale*.25)
    for op, (updates, removals, accepted) in enumerate(operations):
        before = copy.deepcopy(resident)
        old_generation = generation
        # Expected admission is an independent explicit scenario truth table; accepted geometry
        # is then reconstructed from source triangles, never from engine node/portal output.
        if accepted:
            for identity in removals:
                assert identity in resident
                del resident[identity]
            for update in updates:
                identity = update['id']
                assert identity not in resident or resident[identity]['revision'] < update['revision']
                resident[identity] = copy.deepcopy(update)
            generation += 1
        else:
            assert resident == before and generation == old_generation
        faces = topology(resident)
        nodes = [[node, f['region'], list(map(bits,f['centre'])), f['neighbours']]
                 for node,f in sorted(faces.items())]
        expected.append(dict(n=n,op=op,ok=accepted,generation=generation,
                             tiles=[[identity,t['revision']] for identity,t in sorted(resident.items())],
                             nodes=nodes,path=path(faces,start,goal)))

result = subprocess.run([args.exe,'wire'],input='\n'.join(map(str,seeds))+'\n',
                        capture_output=True,text=True,timeout=180,check=False)
assert result.returncode == 0, result.stderr
assert len(result.stdout) < 32*1024*1024
actual = [json.loads(line) for line in result.stdout.splitlines()]
assert len(actual) == len(expected) == 2048
assert sum(e['ok'] for e in expected) == 1280
for a,e in zip(actual,expected):
    funnel = a.pop('funnel')
    assert a == e, (a,e)
    if e['path'] is None:
        assert funnel is None
    else:
        x,z,scale,y = geometry(seeds[e['n']])
        endpoints = [(x+scale*.25,y,z+scale*.75),(x+scale*2.75,y,z+scale*.25)]
        assert len(funnel) == 2
        for point,reference in zip(funnel,endpoints):
            assert all(math.isfinite(v) and abs(v-r) <= 1e-8 for v,r in zip(point,reference)), (point,reference)
        for k in range(33):
            ratio = k/32
            point = [funnel[0][i]+ratio*(funnel[1][i]-funnel[0][i]) for i in range(3)]
            assert x-1e-8 <= point[0] <= x+3*scale+1e-8
            assert z-1e-8 <= point[2] <= z+scale+1e-8 and abs(point[1]-y) <= 1e-8
print('NAVMESH_BATCH_PROCESS cohorts128=1 operations16=1 snapshots2048=1 commits1280=1 independent_triangles_edges=1 complete_node_bits_regions_neighbours=1 exact_revisions_generation=1 independent_connectivity=1 analytic_funnel_surface=1 mixed_update_unload=1 rejected_state_retained=1 max_revision=1 permutations=1 no_engine_import=1')
