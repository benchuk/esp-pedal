#!/usr/bin/env python3
"""Merge chains of collinear same-width same-layer segments (text-level, avoids pcbnew Remove crash)."""
import re, sys
from collections import defaultdict

def main(src, dst):
    txt = open(src).read()
    seg_re = re.compile(r'\n\t\(segment\n\t\t\(start ([\d.\-]+) ([\d.\-]+)\)\n\t\t\(end ([\d.\-]+) ([\d.\-]+)\)\n\t\t\(width ([\d.\-]+)\)\n\t\t\(layer "([^"]+)"\)\n\t\t\(net (\d+)\)\n\t\t\(uuid "[^"]+"\)\n\t\)')
    segs = []
    for m in seg_re.finditer(txt):
        x1, y1, x2, y2, w, layer, net = m.groups()
        segs.append(dict(a=(round(float(x1)*1e4), round(float(y1)*1e4)), b=(round(float(x2)*1e4), round(float(y2)*1e4)),
                         w=w, layer=layer, net=net, span=m.span(), dead=False))
    vias = set()
    for m in re.finditer(r'\n\t\(via\n\t\t\(at ([\d.\-]+) ([\d.\-]+)\)', txt):
        vias.add((round(float(m.group(1))*1e4), round(float(m.group(2))*1e4)))
    # pads are not considered; a joint under a pad is harmless to merge
    total = 0; changed = True
    while changed:
        changed = False
        ends = defaultdict(list)
        for i, s in enumerate(segs):
            if s['dead']: continue
            ends[s['a']].append((i, 'a')); ends[s['b']].append((i, 'b'))
        for key, lst in ends.items():
            if len(lst) != 2 or key in vias: continue
            (i, ei), (j, ej) = lst
            if i == j or segs[i]['dead'] or segs[j]['dead']: continue
            A, B = segs[i], segs[j]
            if A['layer'] != B['layer'] or A['net'] != B['net'] or A['w'] != B['w']: continue
            pa = A['b'] if ei == 'a' else A['a']
            pb = B['b'] if ej == 'a' else B['a']
            d1 = (key[0]-pa[0], key[1]-pa[1]); d2 = (pb[0]-key[0], pb[1]-key[1])
            if d1[0]*d2[1] == d1[1]*d2[0] and d1[0]*d2[0] + d1[1]*d2[1] > 0:
                A['a'], A['b'] = pa, pb
                B['dead'] = True; changed = True; total += 1
    # rebuild text
    out = []; pos = 0
    def fmt(v): 
        s = ('%.4f' % (v/1e4)).rstrip('0').rstrip('.')
        return s
    for s in segs:
        st, en = s['span']
        out.append(txt[pos:st]); pos = en
        if s['dead']:
            # drop preceding newline already excluded; remove
            if out[-1].endswith('\n'): out[-1] = out[-1][:-1]
            continue
        block = txt[st:en]
        block = re.sub(r'\(start [\d.\-]+ [\d.\-]+\)', '(start %s %s)' % (fmt(s['a'][0]), fmt(s['a'][1])), block)
        block = re.sub(r'\(end [\d.\-]+ [\d.\-]+\)', '(end %s %s)' % (fmt(s['b'][0]), fmt(s['b'][1])), block)
        out.append(block)
    out.append(txt[pos:])
    open(dst, 'w').write(''.join(out))
    print('segments', len(segs), 'merged', total)

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
