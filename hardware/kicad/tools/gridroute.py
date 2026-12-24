#!/usr/bin/env python3
"""Grid A* router (F.Cu / B.Cu, through vias) for finishing unrouted connections.
Obstacles are rasterised exactly with shapely. KiCad DRC is the final judge."""
import math, heapq
import numpy as np
import pcbnew
from shapely.geometry import LineString, Point, Polygon, box
from shapely import affinity

RES = 0.05
BW, BH = 140.0, 92.0
NX, NY = int(BW / RES) + 1, int(BH / RES) + 1
LAYERS = [pcbnew.F_Cu, pcbnew.B_Cu]
VIA_D, VIA_DRILL = 0.6, 0.3

def mm(v): return v / 1e6

def pad_poly(p, layer):
    pos = p.GetPosition(); cx, cy = mm(pos.x), mm(pos.y)
    sx, sy = mm(p.GetSize().x), mm(p.GetSize().y)
    sh = p.GetShape(layer)
    if sh == pcbnew.PAD_SHAPE_CIRCLE:
        g = Point(cx, cy).buffer(sx / 2, quad_segs=12)
    elif sh == pcbnew.PAD_SHAPE_OVAL:
        if sx >= sy:
            g = LineString([(cx - (sx - sy) / 2, cy), (cx + (sx - sy) / 2, cy)]).buffer(sy / 2, quad_segs=12)
        else:
            g = LineString([(cx, cy - (sy - sx) / 2), (cx, cy + (sy - sx) / 2)]).buffer(sx / 2, quad_segs=12)
    else:
        g = box(cx - sx / 2, cy - sy / 2, cx + sx / 2, cy + sy / 2)
        if sh == pcbnew.PAD_SHAPE_ROUNDRECT:
            r = mm(p.GetRoundRectCornerRadius(layer))
            if r > 0:
                g = box(cx - sx / 2 + r, cy - sy / 2 + r, cx + sx / 2 - r, cy + sy / 2 - r).buffer(r, quad_segs=6)
        elif sh == pcbnew.PAD_SHAPE_CHAMFERED_RECT:
            pass
    ang = p.GetOrientationDegrees()
    if ang:
        g = affinity.rotate(g, ang, origin=(cx, cy))
    return g

class Grid:
    def __init__(self, board, clr=0.15, hole_clr=0.51, edge_clr=0.31):
        self.b = board; self.clr = clr; self.hole_clr = hole_clr
        self.items = []  # (net, geom_by_layer dict, hole_geom or None, kind)
        for t in board.GetTracks():
            n = t.GetNetname()
            if t.GetClass() == 'PCB_VIA':
                c = Point(mm(t.GetPosition().x), mm(t.GetPosition().y))
                g = c.buffer(mm(t.GetWidth(pcbnew.F_Cu)) / 2, quad_segs=12)
                h = c.buffer(mm(t.GetDrillValue()) / 2, quad_segs=12)
                self.items.append((n, {0: g, 1: g}, h, 'via', t))
            else:
                li = LAYERS.index(t.GetLayer()) if t.GetLayer() in LAYERS else None
                a = (mm(t.GetStart().x), mm(t.GetStart().y)); e = (mm(t.GetEnd().x), mm(t.GetEnd().y))
                ls = LineString([a, e]) if a != e else Point(a)
                g = ls.buffer(mm(t.GetWidth()) / 2, quad_segs=8)
                d = {0: g, 1: g} if li is None else {li: g}
                self.items.append((n, d, None, 'trk', t))
        for f in board.GetFootprints():
            for p in f.Pads():
                d = {}
                for li, L in enumerate(LAYERS):
                    if p.IsOnLayer(L): d[li] = pad_poly(p, L)
                h = None
                if p.GetDrillSize().x > 0:
                    c = Point(mm(p.GetPosition().x), mm(p.GetPosition().y))
                    dx, dy = mm(p.GetDrillSize().x), mm(p.GetDrillSize().y)
                    if abs(dx - dy) < 1e-6: h = c.buffer(dx / 2, quad_segs=12)
                    else:
                        if dx >= dy: h = LineString([(c.x - (dx - dy) / 2, c.y), (c.x + (dx - dy) / 2, c.y)]).buffer(dy / 2)
                        else: h = LineString([(c.x, c.y - (dy - dx) / 2), (c.x, c.y + (dy - dx) / 2)]).buffer(dx / 2)
                        h = affinity.rotate(h, p.GetOrientationDegrees(), origin=(c.x, c.y))
                if d or h: self.items.append((p.GetNetname(), d, h, 'pad', p))
        # zones on outer layers (filled copper)
        for z in board.Zones():
            if z.GetIsRuleArea(): continue
            for li, L in enumerate(LAYERS):
                if z.IsOnLayer(L) and z.HasFilledPolysForLayer(L):
                    ps = z.GetFilledPolysList(L)
                    for i in range(ps.OutlineCount()):
                        o = ps.COutline(i)
                        poly = Polygon([(mm(o.CPoint(k).x), mm(o.CPoint(k).y)) for k in range(o.PointCount())],
                                       [[(mm(ps.Hole(i, j).CPoint(k).x), mm(ps.Hole(i, j).CPoint(k).y)) for k in range(ps.Hole(i, j).PointCount())] for j in range(ps.HoleCount(i))])
                        self.items.append((z.GetNetname(), {li: poly}, None, 'zone', z))
        self.keepouts = []
        for z in board.Zones():
            if z.GetIsRuleArea():
                o = z.Outline().COutline(0)
                self.keepouts.append(Polygon([(mm(o.CPoint(k).x), mm(o.CPoint(k).y)) for k in range(o.PointCount())]))
        self.edge_clr = edge_clr
        xs = np.arange(NX) * RES; ys = np.arange(NY) * RES
        self.XS, self.YS = np.meshgrid(xs, ys)

    @staticmethod
    def _burn(mask, geom):
        if geom.is_empty: return
        minx, miny, maxx, maxy = geom.bounds
        i0 = max(0, int(math.floor(minx / RES))); i1 = min(NX - 1, int(math.ceil(maxx / RES)))
        j0 = max(0, int(math.floor(miny / RES))); j1 = min(NY - 1, int(math.ceil(maxy / RES)))
        if i1 < i0 or j1 < j0: return
        from shapely import contains_xy
        ii, jj = np.meshgrid(np.arange(i0, i1 + 1), np.arange(j0, j1 + 1))
        sub = contains_xy(geom, ii * RES, jj * RES)
        mask[j0:j1 + 1, i0:i1 + 1] |= sub

    def masks(self, net, width):
        """Return (track_blocked[2], via_blocked) for routing net."""
        tb = np.zeros((2, NY, NX), bool); vb = np.zeros((NY, NX), bool)
        r = width / 2
        for n, d, h, kind, obj in self.items:
            same = (n == net)
            for li, g in d.items():
                if not same:
                    self._burn(tb[li], g.buffer(self.clr + r, quad_segs=6))
                # via copper must clear other-net copper on both layers
            if not same:
                for li, g in d.items():
                    self._burn(vb, g.buffer(self.clr + VIA_D / 2, quad_segs=6))
            if h is not None:
                # new track hole clearance: tracks have no holes; vias need hole clearance to other holes
                self._burn(vb, h.buffer(self.hole_clr + VIA_DRILL / 2, quad_segs=6))
            if not same and h is not None:
                for li in range(2):
                    self._burn(tb[li], h.buffer(self.hole_clr + r, quad_segs=6))
        # holes of same-net pads: via in pad is allowed only if... avoid via-in-pad generally, but same net holes still need hole-to-hole
        for k in self.keepouts:
            for li in range(2):
                self._burn(tb[li], k.buffer(r)); self._burn(vb, k.buffer(VIA_D / 2))
        e = self.edge_clr
        for li in range(2):
            tb[li] |= (self.XS < e + r) | (self.XS > BW - e - r) | (self.YS < e + r) | (self.YS > BH - e - r)
        vb |= (self.XS < e + VIA_D / 2) | (self.XS > BW - e - VIA_D / 2) | (self.YS < e + VIA_D / 2) | (self.YS > BH - e - VIA_D / 2)
        return tb, vb

    def net_cells(self, net):
        """cells covered by copper of net on each layer (for start/goal sets)"""
        m = np.zeros((2, NY, NX), bool)
        for n, d, h, kind, obj in self.items:
            if n != net: continue
            for li, g in d.items():
                self._burn(m[li], g)
        return m

def astar(tb, vb, starts, goals, via_cost=30, margin=None, turn_cost=8, max_iter=150000):
    """starts/goals: sets of (li, i, j). Manhattan (4-connected) with turn penalty -> long straight runs."""
    goalset = set(goals)
    gx = np.array([g[1] for g in goals]); gy = np.array([g[2] for g in goals])
    gcx, gcy = gx.mean(), gy.mean()
    openh = []; g_cost = {}; came = {}
    for s in starts:
        if tb[s[0], s[2], s[1]]: continue
        st = (s[0], s[1], s[2], 0)
        g_cost[st] = 0; heapq.heappush(openh, (0, st))
    dirs = [(1,0),(-1,0),(0,1),(0,-1)]
    it = 0
    while openh:
        f, cur = heapq.heappop(openh)
        it += 1
        if it > max_iter:
            return None, it
        li, i, j, d = cur
        if (li, i, j) in goalset:
            path = [(li, i, j)]
            while cur in came:
                cur = came[cur]; path.append((cur[0], cur[1], cur[2]))
            return path[::-1], it
        gc = g_cost[cur]
        for k, (dx, dy) in enumerate(dirs, start=1):
            ni, nj = i + dx, j + dy
            if not (0 <= ni < NX and 0 <= nj < NY): continue
            if tb[li, nj, ni]: continue
            ng = gc + 1 + (turn_cost if d not in (0, k) else 0)
            ns = (li, ni, nj, k)
            if ng < g_cost.get(ns, 1e18):
                g_cost[ns] = ng; came[ns] = cur
                heapq.heappush(openh, (ng + math.hypot(ni - gcx, nj - gcy), ns))
        if not vb[j, i]:
            ns = (1 - li, i, j, 0); ng = gc + via_cost
            if ng < g_cost.get(ns, 1e18):
                g_cost[ns] = ng; came[ns] = cur
                heapq.heappush(openh, (ng + math.hypot(i - gcx, j - gcy), ns))
    return None, it
