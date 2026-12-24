#!/usr/bin/env python3
"""Finish remaining Rev 2.0 unrouted nets cleanly at 0.10mm grid + 0.128mm JLCPCB 4L clearance."""
import sys, os, time, math, heapq, json, re
sys.path.insert(0, "/workspace/esp-pedal/hardware/kicad/tools")
import numpy as np, pcbnew
from shapely.geometry import LineString, Point, box
from shapely.affinity import rotate, translate
from shapely import contains_xy
from islands import islands, describe

ROOT = "/workspace/esp-pedal/hardware/kicad"
SRC = os.path.join(ROOT, "esp-pedal.kicad_pcb")
board = pcbnew.LoadBoard(SRC)

BW, BH = 140.0, 92.0
RES = 0.10
NX, NY = int(round(BW / RES)) + 1, int(round(BH / RES)) + 1
LAYERS = [pcbnew.F_Cu, pcbnew.B_Cu]
VIA_D, VIA_DRILL = 0.52, 0.30
TRACK_W = 0.14
CLR = 0.128

def to_mm(v): return pcbnew.ToMM(v)

def pad_geom(pad):
    pos = pad.GetPosition(); cx, cy = to_mm(pos.x), to_mm(pos.y)
    sz = pad.GetSize(); w, h = to_mm(sz.x), to_mm(sz.y)
    ang = pad.GetOrientationDegrees()
    if pad.GetShape() == pcbnew.PAD_SHAPE_CIRCLE:
        g = Point(cx, cy).buffer(w / 2.0, quad_segs=6)
    else:
        g = box(-w/2, -h/2, w/2, h/2)
        if abs(ang) > 0.1: g = rotate(g, -ang, origin=(0,0))
        g = translate(g, cx, cy)
    ds = pad.GetDrillSize()
    drill = Point(cx, cy).buffer(max(to_mm(ds.x), to_mm(ds.y))/2.0, quad_segs=6) if ds.x > 0 else None
    return g, drill

XS, YS = np.meshgrid(np.arange(NX)*RES, np.arange(NY)*RES)

def build_items(board):
    items = []
    for fp in board.GetFootprints():
        for pad in fp.Pads():
            n = pad.GetNetname(); g, h = pad_geom(pad); ls = pad.GetLayerSet()
            d = {li: g for li, L in enumerate(LAYERS) if ls.Contains(L)}
            items.append((n, d, h, 'pad', pad))
    for t in board.GetTracks():
        n = t.GetNetname()
        if t.GetClass() == 'PCB_VIA':
            p = t.GetPosition(); cx, cy = to_mm(p.x), to_mm(p.y)
            g = Point(cx, cy).buffer(to_mm(t.GetWidth())/2.0, quad_segs=6)
            h = Point(cx, cy).buffer(to_mm(t.GetDrillValue())/2.0, quad_segs=6)
            items.append((n, {0: g, 1: g}, h, 'via', t))
        elif t.GetLayer() in LAYERS:
            li = LAYERS.index(t.GetLayer()); s, e = t.GetStart(), t.GetEnd()
            g = LineString([(to_mm(s.x), to_mm(s.y)), (to_mm(e.x), to_mm(e.y))]).buffer(to_mm(t.GetWidth())/2.0, quad_segs=4)
            items.append((n, {li: g}, None, 'trk', t))
    return items

def burn(mask, geom):
    minx, miny, maxx, maxy = geom.bounds
    i0 = max(0, int(math.floor(minx/RES))); i1 = min(NX-1, int(math.ceil(maxx/RES)))
    j0 = max(0, int(math.floor(miny/RES))); j1 = min(NY-1, int(math.ceil(maxy/RES)))
    if i1 < i0 or j1 < j0: return
    ii, jj = np.meshgrid(np.arange(i0, i1+1), np.arange(j0, j1+1))
    mask[j0:j1+1, i0:i1+1] |= contains_xy(geom, ii*RES, jj*RES)

def build_masks(items, net):
    tb = np.zeros((2, NY, NX), bool); vb = np.zeros((NY, NX), bool)
    r = TRACK_W / 2.0
    for n, d, h, kind, obj in items:
        same = (n == net)
        if not same:
            for li, g in d.items():
                burn(tb[li], g.buffer(CLR + r, quad_segs=4))
                burn(vb, g.buffer(CLR + VIA_D/2.0, quad_segs=4))
        if h is not None:
            burn(vb, h.buffer(0.18 + VIA_DRILL/2.0, quad_segs=4))
            if not same:
                for li in range(2): burn(tb[li], h.buffer(0.18 + r, quad_segs=4))
    ko = box(133.0, 26.0, 140.0, 70.0)
    for li in range(2): burn(tb[li], ko.buffer(r))
    burn(vb, ko.buffer(VIA_D/2.0))
    e = 0.35
    for li in range(2):
        tb[li] |= (XS < e+r) | (XS > BW-e-r) | (YS < e+r) | (YS > BH-e-r)
    vb |= (XS < e+VIA_D/2) | (XS > BW-e-VIA_D/2) | (YS < e+VIA_D/2) | (YS > BH-e-VIA_D/2)
    return tb, vb

def island_cells(items, isl, tb):
    m = np.zeros((2, NY, NX), bool)
    ids = {x.m_Uuid.AsString() for x in isl}
    for n, d, h, kind, obj in items:
        if obj.m_Uuid.AsString() in ids:
            for li, g in d.items(): burn(m[li], g.buffer(RES*0.4, quad_segs=4))
    out = []
    for li in range(2):
        js, iss = np.nonzero(m[li])
        for i, j in zip(iss, js):
            if not tb[li, j, i]: out.append((li, int(i), int(j)))
    return out

def astar(tb, vb, starts, goals, via_cost=24, turn_cost=3, max_iter=180000):
    if not starts or not goals: return None, 0
    goalset = set(goals)
    gx = np.array([g[1] for g in goals]); gy = np.array([g[2] for g in goals])
    gcx, gcy = float(gx.mean()), float(gy.mean())
    openh = []; g_cost = {}; came = {}
    for s in starts:
        st = (s[0], s[1], s[2], 0); g_cost[st] = 0
        heapq.heappush(openh, (1.6*math.hypot(s[1]-gcx, s[2]-gcy), st))
    dirs = [(1,0),(-1,0),(0,1),(0,-1)]
    it = 0
    while openh:
        f, cur = heapq.heappop(openh); it += 1
        if it > max_iter: return None, it
        li, i, j, d = cur
        if (li, i, j) in goalset:
            path = [(li, i, j)]
            while cur in came:
                cur = came[cur]; path.append((cur[0], cur[1], cur[2]))
            return path[::-1], it
        gc = g_cost[cur]
        for k, (dx, dy) in enumerate(dirs, start=1):
            ni, nj = i+dx, j+dy
            if not (0 <= ni < NX and 0 <= nj < NY) or tb[li, nj, ni]: continue
            ng = gc + 1 + (turn_cost if d not in (0, k) else 0)
            ns = (li, ni, nj, k)
            if ng < g_cost.get(ns, 1e18):
                g_cost[ns] = ng; came[ns] = cur
                heapq.heappush(openh, (ng + 1.6*math.hypot(ni-gcx, nj-gcy), ns))
        if not vb[j, i]:
            ns = (1-li, i, j, 0); ng = gc + via_cost
            if ng < g_cost.get(ns, 1e18):
                g_cost[ns] = ng; came[ns] = cur
                heapq.heappush(openh, (ng + 1.6*math.hypot(i-gcx, j-gcy), ns))
    return None, it

def simplify(path):
    if len(path) < 3: return path
    out = [path[0]]
    for k in range(1, len(path)-1):
        a, b, c = out[-1], path[k], path[k+1]
        if a[0] == b[0] == c[0]:
            d1 = (b[1]-a[1], b[2]-a[2]); d2 = (c[1]-b[1], c[2]-b[2])
            if d1[0]*d2[1] == d1[1]*d2[0] and d1[0]*d2[0]+d1[1]*d2[1] > 0: continue
        out.append(b)
    out.append(path[-1])
    return out

def commit(board, path, net):
    nc = board.GetNetcodeFromNetname(net)
    path = simplify(path)
    for a, b in zip(path, path[1:]):
        if a[0] != b[0]:
            v = pcbnew.PCB_VIA(board)
            v.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(a[1]*RES), pcbnew.FromMM(a[2]*RES)))
            v.SetWidth(pcbnew.FromMM(VIA_D)); v.SetDrill(pcbnew.FromMM(VIA_DRILL))
            v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); v.SetNetCode(nc)
            board.Add(v)
        elif (a[1], a[2]) != (b[1], b[2]):
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(pcbnew.VECTOR2I(pcbnew.FromMM(a[1]*RES), pcbnew.FromMM(a[2]*RES)))
            t.SetEnd(pcbnew.VECTOR2I(pcbnew.FromMM(b[1]*RES), pcbnew.FromMM(b[2]*RES)))
            t.SetWidth(pcbnew.FromMM(TRACK_W)); t.SetLayer(LAYERS[a[0]]); t.SetNetCode(nc)
            board.Add(t)

d = json.load(open(os.path.join(ROOT, "drc4.json")))
nets = []
for u in d["unconnected_items"]:
    for it in u["items"]:
        m = re.search(r"\[([^\]]+)\]", it["description"])
        if m and m.group(1) not in nets: nets.append(m.group(1))

routed = 0; failed = []
for net in nets:
    for _ in range(4):
        isls = islands(board, net)
        if len(isls) < 2: break
        items = build_items(board)
        tb, vb = build_masks(items, net)
        starts = island_cells(items, isls[1], tb)
        goals = island_cells(items, isls[0], tb)
        t0 = time.time()
        path, it = astar(tb, vb, starts, goals)
        if path is None:
            print(f"  [{net}] FAIL {describe(isls[1][0])} (s={len(starts)} g={len(goals)} it={it} {time.time()-t0:.2f}s)", flush=True)
            failed.append(net); break
        commit(board, path, net)
        routed += 1
        print(f"  [{net}] ROUTED {describe(isls[1][0])} (it={it}, {time.time()-t0:.2f}s)", flush=True)

print(f"Finished: routed={routed}, still_failed={failed}", flush=True)
pcbnew.ZONE_FILLER(board).Fill(board.Zones())
pcbnew.SaveBoard(SRC, board)
