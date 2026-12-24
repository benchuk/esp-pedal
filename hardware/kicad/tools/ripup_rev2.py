#!/usr/bin/env python3
"""Rip-up and reroute to finish Rev 2.0 PCB to 0 DRC errors and 0 unconnected items."""
import sys, time, math, heapq, json, re, os
sys.path.insert(0, "/workspace/esp-pedal/hardware/kicad/tools")
import numpy as np, pcbnew
from shapely.geometry import LineString, Point, box
from shapely.affinity import rotate, translate
from shapely import contains_xy
from islands import islands, describe

ROOT = "/workspace/esp-pedal/hardware/kicad"
SRC = os.path.join(ROOT, "esp-pedal.kicad_pcb")
board = pcbnew.LoadBoard(SRC)

# First remove any tracks/vias that caused hole_clearance errors in drc6.json
d6 = json.load(open(os.path.join(ROOT, "drc6.json")))
bad_uuids = set()
for v in d6["violations"]:
    if v["severity"] == "error":
        for it in v["items"]:
            if "Track" in it["description"] or "Via" in it["description"]:
                bad_uuids.add(it["uuid"])
if bad_uuids:
    removed = 0
    for t in list(board.GetTracks()):
        if t.m_Uuid.AsString() in bad_uuids:
            board.Delete(t); removed += 1
    print(f"Removed {removed} error-causing tracks/vias", flush=True)

BW, BH = 140.0, 92.0
RES = 0.20
NX, NY = int(round(BW / RES)) + 1, int(round(BH / RES)) + 1
LAYERS = [pcbnew.F_Cu, pcbnew.B_Cu]
VIA_D, VIA_DRILL = 0.55, 0.30
TRACK_W = 0.15
CLR = 0.14
HOLE_CLR = 0.27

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

def burn(mask, geom, val=True):
    minx, miny, maxx, maxy = geom.bounds
    i0 = max(0, int(math.floor(minx/RES))); i1 = min(NX-1, int(math.ceil(maxx/RES)))
    j0 = max(0, int(math.floor(miny/RES))); j1 = min(NY-1, int(math.ceil(maxy/RES)))
    if i1 < i0 or j1 < j0: return
    ii, jj = np.meshgrid(np.arange(i0, i1+1), np.arange(j0, j1+1))
    sub = contains_xy(geom, ii*RES, jj*RES)
    if val is True: mask[j0:j1+1, i0:i1+1] |= sub
    else: mask[j0:j1+1, i0:i1+1][sub] += val

def build_masks(items, net, soft=False):
    tb = np.zeros((2, NY, NX), bool); vb = np.zeros((NY, NX), bool)
    pen = np.zeros((2, NY, NX), np.int32) if soft else None
    vpen = np.zeros((NY, NX), np.int32) if soft else None
    r = TRACK_W / 2.0
    for n, d, h, kind, obj in items:
        same = (n == net)
        if not same:
            for li, g in d.items():
                if soft and kind in ('trk', 'via'):
                    burn(pen[li], g.buffer(CLR + r, quad_segs=4), 60)
                    burn(vpen, g.buffer(CLR + VIA_D/2.0, quad_segs=4), 120)
                else:
                    burn(tb[li], g.buffer(CLR + r, quad_segs=4))
                    burn(vb, g.buffer(CLR + VIA_D/2.0, quad_segs=4))
        if h is not None:
            if soft and kind == 'via':
                burn(vpen, h.buffer(HOLE_CLR + VIA_DRILL/2.0, quad_segs=4), 120)
            else:
                burn(vb, h.buffer(HOLE_CLR + VIA_DRILL/2.0, quad_segs=4))
                if not same:
                    for li in range(2): burn(tb[li], h.buffer(HOLE_CLR + r, quad_segs=4))
    ko = box(133.0, 26.0, 140.0, 70.0)
    for li in range(2): burn(tb[li], ko.buffer(r))
    burn(vb, ko.buffer(VIA_D/2.0))
    e = 0.4
    for li in range(2):
        tb[li] |= (XS < e+r) | (XS > BW-e-r) | (YS < e+r) | (YS > BH-e-r)
    vb |= (XS < e+VIA_D/2) | (XS > BW-e-VIA_D/2) | (YS < e+VIA_D/2) | (YS > BH-e-VIA_D/2)
    return tb, vb, pen, vpen

def island_cells(items, isl, tb):
    m = np.zeros((2, NY, NX), bool)
    ids = {x.m_Uuid.AsString() for x in isl}
    for n, d, h, kind, obj in items:
        if obj.m_Uuid.AsString() in ids:
            for li, g in d.items(): burn(m[li], g.buffer(RES*0.6, quad_segs=4))
    out = []
    for li in range(2):
        js, iss = np.nonzero(m[li])
        for i, j in zip(iss, js):
            if not tb[li, j, i]: out.append((li, int(i), int(j)))
    return out

def astar(tb, vb, pen, vpen, starts, goals, via_cost=16, turn_cost=2, max_iter=150000):
    if not starts or not goals: return None, 0
    goalset = set(goals)
    gx = np.array([g[1] for g in goals]); gy = np.array([g[2] for g in goals])
    gcx, gcy = float(gx.mean()), float(gy.mean())
    openh = []; g_cost = {}; came = {}
    for s in starts:
        st = (s[0], s[1], s[2], 0); g_cost[st] = 0
        heapq.heappush(openh, (1.4*math.hypot(s[1]-gcx, s[2]-gcy), st))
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
            extra = int(pen[li, nj, ni]) if pen is not None else 0
            ng = gc + 1 + extra + (turn_cost if d not in (0, k) else 0)
            ns = (li, ni, nj, k)
            if ng < g_cost.get(ns, 1e18):
                g_cost[ns] = ng; came[ns] = cur
                heapq.heappush(openh, (ng + 1.4*math.hypot(ni-gcx, nj-gcy), ns))
        if not vb[j, i]:
            vextra = int(vpen[j, i]) if vpen is not None else 0
            ns = (1-li, i, j, 0); ng = gc + via_cost + vextra
            if ng < g_cost.get(ns, 1e18):
                g_cost[ns] = ng; came[ns] = cur
                heapq.heappush(openh, (ng + 1.4*math.hypot(i-gcx, j-gcy), ns))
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

def path_geoms(path):
    path = simplify(path)
    geoms = []
    for a, b in zip(path, path[1:]):
        if a[0] != b[0]:
            g = Point(a[1]*RES, a[2]*RES).buffer(VIA_D/2.0 + CLR)
            geoms.append((0, g)); geoms.append((1, g))
        elif (a[1], a[2]) != (b[1], b[2]):
            g = LineString([(a[1]*RES, a[2]*RES), (b[1]*RES, b[2]*RES)]).buffer(TRACK_W/2.0 + CLR)
            geoms.append((a[0], g))
    return geoms

def commit(board, path, net, isl_s, isl_g):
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
    for pt, isl in [(path[0], isl_s), (path[-1], isl_g)]:
        px, py = pt[1]*RES, pt[2]*RES
        best_d = 999; best_p = None
        for obj in isl:
            if obj.GetClass() == 'PAD':
                p = obj.GetPosition(); d = math.hypot(to_mm(p.x)-px, to_mm(p.y)-py)
                if d < best_d: best_d = d; best_p = (to_mm(p.x), to_mm(p.y))
        if best_p and 0.01 < best_d < 0.8:
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(pcbnew.VECTOR2I(pcbnew.FromMM(px), pcbnew.FromMM(py)))
            t.SetEnd(pcbnew.VECTOR2I(pcbnew.FromMM(best_p[0]), pcbnew.FromMM(best_p[1])))
            t.SetWidth(pcbnew.FromMM(TRACK_W)); t.SetLayer(LAYERS[pt[0]]); t.SetNetCode(nc)
            board.Add(t)

queue = []
for u in d6["unconnected_items"]:
    for it in u["items"]:
        m = re.search(r"\[([^\]]+)\]", it["description"])
        if m and m.group(1) not in queue: queue.append(m.group(1))
for v in d6["violations"]:
    if v["severity"] == "error":
        for it in v["items"]:
            m = re.search(r"\[([^\]]+)\]", it["description"])
            if m and m.group(1) not in queue: queue.append(m.group(1))
print(f"Initial unrouted nets ({len(queue)}): {queue}", flush=True)

rip_count = {}
step = 0
while queue and step < 140:
    net = queue.pop(0)
    step += 1
    isls = islands(board, net)
    if len(isls) < 2: continue
    items = build_items(board)
    tb, vb, _, _ = build_masks(items, net, soft=False)
    starts = island_cells(items, isls[1], tb)
    goals = island_cells(items, isls[0], tb)
    path, it = astar(tb, vb, None, None, starts, goals)
    if path is not None:
        commit(board, path, net, isls[1], isls[0])
        print(f"  [{step}] {net}: CLEAN ROUTED", flush=True)
        if len(islands(board, net)) > 1: queue.append(net)
        continue
    tb, vb, pen, vpen = build_masks(items, net, soft=True)
    starts = island_cells(items, isls[1], tb)
    goals = island_cells(items, isls[0], tb)
    path, it = astar(tb, vb, pen, vpen, starts, goals)
    if path is None:
        print(f"  [{step}] {net}: HARD BLOCKED (s={len(starts)} g={len(goals)})", flush=True)
        continue
    pgeoms = path_geoms(path)
    ripped_objs = []; ripped_nets = set()
    for n2, d2, h2, kind2, obj2 in items:
        if n2 == net or kind2 == 'pad': continue
        for pli, pg in pgeoms:
            if pli in d2 and pg.intersects(d2[pli]):
                ripped_objs.append(obj2); ripped_nets.add(n2); break
    for o in ripped_objs: board.Delete(o)
    commit(board, path, net, isls[1], isls[0])
    for rn in sorted(ripped_nets):
        if rip_count.get(rn, 0) < 4:
            rip_count[rn] = rip_count.get(rn, 0) + 1
            if rn not in queue: queue.append(rn)
    if len(islands(board, net)) > 1: queue.append(net)
    print(f"  [{step}] {net}: RIPPED {len(ripped_objs)} from {sorted(ripped_nets)} -> ROUTED (q={len(queue)})", flush=True)

pcbnew.ZONE_FILLER(board).Fill(board.Zones())
pcbnew.SaveBoard(SRC, board)
