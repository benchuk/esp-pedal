#!/usr/bin/env python3
"""EP-7: finish the remaining unrouted connections of esp-pedal.kicad_pcb with a grid A* router."""
import sys, os, time, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np, pcbnew
import gridroute as G
from gridroute import RES, NX, NY
from islands import islands, describe

def cells_of_island(grid, isl, net):
    m = np.zeros((2, NY, NX), bool)
    ids = {x.m_Uuid.AsString() for x in isl}
    for n, d, h, kind, obj in grid.items:
        if obj.m_Uuid.AsString() in ids:
            for li, g in d.items(): grid._burn(m[li], g)
    return m

def to_set(m):
    out = []
    for li in range(2):
        js, iss = np.nonzero(m[li])
        out += [(li, int(i), int(j)) for i, j in zip(iss, js)]
    return out

def simplify(path):
    if len(path) < 3: return path
    out = [path[0]]
    for k in range(1, len(path) - 1):
        a, b, c = out[-1], path[k], path[k + 1]
        if a[0] == b[0] == c[0]:
            d1 = (b[1] - a[1], b[2] - a[2]); d2 = (c[1] - b[1], c[2] - b[2])
            if d1[0] * d2[1] == d1[1] * d2[0] and d1[0] * d2[0] + d1[1] * d2[1] > 0: continue
        out.append(b)
    out.append(path[-1])
    return out

def commit(board, path, net, width):
    nc = board.GetNetcodeFromNetname(net)
    path = simplify(path)
    added = []
    for a, b in zip(path, path[1:]):
        if a[0] != b[0]:
            v = pcbnew.PCB_VIA(board)
            v.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(a[1] * RES), pcbnew.FromMM(a[2] * RES)))
            v.SetWidth(pcbnew.FromMM(G.VIA_D)); v.SetDrill(pcbnew.FromMM(G.VIA_DRILL))
            v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); v.SetNetCode(nc)
            board.Add(v); added.append(v)
        elif (a[1], a[2]) != (b[1], b[2]):
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(pcbnew.VECTOR2I(pcbnew.FromMM(a[1] * RES), pcbnew.FromMM(a[2] * RES)))
            t.SetEnd(pcbnew.VECTOR2I(pcbnew.FromMM(b[1] * RES), pcbnew.FromMM(b[2] * RES)))
            t.SetWidth(pcbnew.FromMM(width)); t.SetLayer(G.LAYERS[a[0]]); t.SetNetCode(nc)
            board.Add(t); added.append(t)
    return added

def los_clear(tb, li, a, b):
    """supercover line check between grid cells a,b on layer li"""
    (x0, y0), (x1, y1) = a, b
    n = int(max(abs(x1 - x0), abs(y1 - y0)) * 3) + 1
    for k in range(n + 1):
        t = k / n
        x = x0 + (x1 - x0) * t; y = y0 + (y1 - y0) * t
        for xi in {int(math.floor(x + 0.5)), int(math.floor(x)), int(math.ceil(x))}:
            for yi in {int(math.floor(y + 0.5)), int(math.floor(y)), int(math.ceil(y))}:
                # only cells actually touched by the line with track radius handled by mask
                if abs(xi - x) <= 0.5 and abs(yi - y) <= 0.5:
                    if not (0 <= xi < NX and 0 <= yi < NY) or tb[li, yi, xi]: return False
    return True

def shortcut(tb, path):
    pts = simplify(path)
    out = [pts[0]]; k = 0
    while k < len(pts) - 1:
        best = k + 1
        for m in range(len(pts) - 1, k + 1, -1):
            if pts[m][0] != pts[k][0]: continue
            if any(pts[q][0] != pts[k][0] for q in range(k, m + 1)): continue
            if los_clear(tb, pts[k][0], (pts[k][1], pts[k][2]), (pts[m][1], pts[m][2])):
                best = m; break
        out.append(pts[best]); k = best
    return out

def stub_anchor(board, isl, path_end_layer_point):
    """connect the path endpoint to the nearest point on island copper if the grid point is not on copper"""
    pass

def route_net(board, net, width=0.16, clr=0.15):
    isl = islands(board, net)
    if len(isl) < 2: return True
    grid = G.Grid(board, clr=clr)
    tb, vb = grid.masks(net, width)
    main = isl[0]
    ok_all = True
    for other in isl[1:]:
        ms = cells_of_island(grid, main, net); mo = cells_of_island(grid, other, net)
        starts = to_set(mo); goals = to_set(ms)
        t = time.time()
        path, it = G.astar(tb, vb, starts, goals)
        if path is None:
            print(f'  [{net}] FAILED {describe(other[0])} islands starts={len(starts)} goals={len(goals)} exp={it}')
            ok_all = False; continue
        added = commit(board, path, net, width)
        vias = sum(1 for a in added if a.GetClass() == 'PCB_VIA')
        print(f'  [{net}] routed {describe(other[0])} -> main: {len(path)} cells, {len(added)} items, {vias} vias, {time.time()-t:.1f}s')
        # update main island conceptually: rebuild
        return route_net(board, net, width, clr) if len(isl) > 2 else True
    return ok_all

if __name__ == '__main__':
    src, dst = sys.argv[1], sys.argv[2]
    nets = sys.argv[3].split(',')
    board = pcbnew.LoadBoard(src)
    for n in nets:
        w = 0.3 if n in ('VBUS', 'V9_PROT') else 0.16
        if not route_net(board, n, w):
            if w != 0.16: route_net(board, n, 0.16)
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(dst, board)
