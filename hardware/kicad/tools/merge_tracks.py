#!/usr/bin/env python3
"""Merge chains of collinear, same-width, same-layer track segments into single straight segments."""
import sys, pcbnew
from collections import defaultdict

def merge(board):
    segs = []
    vias = set()
    for t in board.GetTracks():
        if t.GetClass() == 'PCB_VIA':
            vias.add((t.GetPosition().x, t.GetPosition().y)); continue
        if t.GetClass() != 'PCB_TRACK': continue
        s, e = t.GetStart(), t.GetEnd()
        segs.append(dict(a=(s.x, s.y), b=(e.x, e.y), layer=t.GetLayer(), net=t.GetNetCode(), w=t.GetWidth(), obj=t, dead=False))
    total = 0
    changed = True
    while changed:
        changed = False
        ends = defaultdict(list)
        for i, s in enumerate(segs):
            if s['dead']: continue
            ends[s['a']].append((i, 'a')); ends[s['b']].append((i, 'b'))
        for key, lst in ends.items():
            if len(lst) != 2 or key in vias: continue
            (i, ei), (j, ej) = lst
            if i == j: continue
            A, B = segs[i], segs[j]
            if A['layer'] != B['layer'] or A['net'] != B['net'] or A['w'] != B['w']: continue
            pa = A['b'] if ei == 'a' else A['a']
            pb = B['b'] if ej == 'a' else B['a']
            d1 = (key[0] - pa[0], key[1] - pa[1]); d2 = (pb[0] - key[0], pb[1] - key[1])
            if d1[0] * d2[1] == d1[1] * d2[0] and d1[0] * d2[0] + d1[1] * d2[1] > 0:
                A['a'], A['b'] = pa, pb
                B['dead'] = True
                changed = True; total += 1
    for s in segs:
        if s['dead']:
            s['obj'].Delete() if hasattr(s['obj'],'Delete') else board.Remove(s['obj'])
        else:
            s['obj'].SetStart(pcbnew.VECTOR2I(*s['a'])); s['obj'].SetEnd(pcbnew.VECTOR2I(*s['b']))
    return total

if __name__ == '__main__':
    b = pcbnew.LoadBoard(sys.argv[1])
    print('merged', merge(b))
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    pcbnew.SaveBoard(sys.argv[2], b)
