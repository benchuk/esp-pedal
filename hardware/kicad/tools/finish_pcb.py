#!/usr/bin/env python3
"""
Fine 0.10 mm grid cleanup router for the final ~15 unconnected items in esp-pedal.kicad_pcb.
Reads drc-report.json, routes each remaining pair on F.Cu/B.Cu with exact clearance,
drops GND vias at 0.10 mm resolution, re-fills zones, and saves esp-pedal.kicad_pcb.
"""
import heapq, json, math, os, time
import numpy as np
import pcbnew

ROOT = "/workspace/esp-pedal/hardware/kicad"
PCB_PATH = os.path.join(ROOT, "esp-pedal.kicad_pcb")
DRC_JSON = os.path.join(ROOT, "drc-report.json")

BOARD_W = 155.0
BOARD_H = 98.0
GRID = 0.125   # 0.125 mm fine grid (1241 x 785) -> 3 cells = 0.375 mm pitch (0.225 mm gap >> 0.14 mm rule!)
NX = int(round(BOARD_W / GRID)) + 1
NY = int(round(BOARD_H / GRID)) + 1

TRK_W = 0.15
VIA_D = 0.60
VIA_DRILL = 0.30
CLR = 0.155

def mm(v): return pcbnew.FromMM(float(v))
def vec(x, y): return pcbnew.VECTOR2I(mm(x), mm(y))
def gx_of(x): return max(0, min(NX - 1, int(round(x / GRID))))
def gy_of(y): return max(0, min(NY - 1, int(round(y / GRID))))

class FineRouter:
    def __init__(self, board):
        self.board = board
        self.occ = np.zeros((2, NY, NX), dtype=np.int32)
        self.via_blk = np.zeros((NY, NX), dtype=np.int32)
        self.drill_blk = np.zeros((NY, NX), dtype=np.uint8)
        self.pad_list = []
        self.via_list = []
        self.track_list = [[], []]
        self._build_maps()

    def _stamp_rect(self, arr, x1, y1, x2, y2, val):
        gx1 = max(0, int(math.floor(x1 / GRID)))
        gx2 = min(NX - 1, int(math.ceil(x2 / GRID)))
        gy1 = max(0, int(math.floor(y1 / GRID)))
        gy2 = min(NY - 1, int(math.ceil(y2 / GRID)))
        if gx1 > gx2 or gy1 > gy2: return
        sub = arr[gy1:gy2+1, gx1:gx2+1]
        if val == -1:
            sub[:] = -1
        else:
            conflict = (sub != 0) & (sub != val)
            sub[sub == 0] = val
            sub[conflict] = -1

    def _stamp_drill(self, x, y, r=0.82):
        gx1 = max(0, int(math.floor((x - r) / GRID)))
        gx2 = min(NX - 1, int(math.ceil((x + r) / GRID)))
        gy1 = max(0, int(math.floor((y - r) / GRID)))
        gy2 = min(NY - 1, int(math.ceil((y + r) / GRID)))
        self.drill_blk[gy1:gy2+1, gx1:gx2+1] = 1

    def _build_maps(self):
        # Edge & Wi-Fi keepouts
        for a in (self.occ[0], self.occ[1], self.via_blk):
            self._stamp_rect(a, 0, 0, BOARD_W, 0.9, -1)
            self._stamp_rect(a, 0, BOARD_H - 0.9, BOARD_W, BOARD_H, -1)
            self._stamp_rect(a, 0, 0, 0.9, BOARD_H, -1)
            self._stamp_rect(a, BOARD_W - 0.9, 0, BOARD_W, BOARD_H, -1)
            self._stamp_rect(a, 147.6, 19.2, BOARD_W, 64.8, -1)

        # Pads
        trk_clr = TRK_W * 0.5 + CLR + 0.02
        via_clr = VIA_D * 0.5 + CLR + 0.03
        for fp in self.board.GetFootprints():
            ref = fp.GetReference()
            for pad in fp.Pads():
                pos = pad.GetPosition()
                px, py = pos.x / 1e6, pos.y / 1e6
                bb = pad.GetBoundingBox()
                hx, hy = (bb.GetWidth() / 1e6) * 0.5, (bb.GetHeight() / 1e6) * 0.5
                nc = pad.GetNetCode()
                is_tht = pad.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH)
                if pad.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH: nc = -1
                lmask = 3 if is_tht else (1 if pad.IsOnLayer(pcbnew.F_Cu) else 2)
                self.pad_list.append((px, py, hx, hy, lmask, nc))
                val = nc if nc > 0 else -1
                for li in (0, 1):
                    if lmask & (1 << li):
                        self._stamp_rect(self.occ[li], px - hx - trk_clr, py - hy - trk_clr,
                                         px + hx + trk_clr, py + hy + trk_clr, val)
                self._stamp_rect(self.via_blk, px - hx - via_clr, py - hy - via_clr,
                                 px + hx + via_clr, py + hy + via_clr, -1 if is_tht else val)
                if is_tht or pad.GetDrillSize().x > 0:
                    self._stamp_drill(px, py, max(0.82, (pad.GetDrillSize().x / 1e6) * 0.5 + 0.62))
            if ref.startswith("H"):
                pos = fp.GetPosition()
                px, py = pos.x / 1e6, pos.y / 1e6
                for a in (self.occ[0], self.occ[1], self.via_blk):
                    self._stamp_rect(a, px - 3.3, py - 3.3, px + 3.3, py + 3.3, -1)
                self._stamp_drill(px, py, 3.3)

        # Existing tracks & vias
        for tr in self.board.GetTracks():
            nc = tr.GetNetCode()
            if isinstance(tr, pcbnew.PCB_VIA):
                p = tr.GetPosition()
                vx, vy = p.x / 1e6, p.y / 1e6
                self.via_list.append((vx, vy, nc))
                tr_r = VIA_D * 0.5 + TRK_W * 0.5 + CLR + 0.02
                vr = VIA_D + CLR + 0.04
                for li in (0, 1):
                    self._stamp_rect(self.occ[li], vx - tr_r, vy - tr_r, vx + tr_r, vy + tr_r, nc)
                self._stamp_rect(self.via_blk, vx - vr, vy - vr, vx + vr, vy + vr, nc)
                self._stamp_drill(vx, vy, 0.82)
            else:
                lay = tr.GetLayer()
                if lay not in (pcbnew.F_Cu, pcbnew.B_Cu): continue
                li = 0 if lay == pcbnew.F_Cu else 1
                s, e = tr.GetStart(), tr.GetEnd()
                x1, y1, x2, y2 = s.x / 1e6, s.y / 1e6, e.x / 1e6, e.y / 1e6
                w = tr.GetWidth() / 1e6
                self.track_list[li].append((x1, y1, x2, y2, w, nc))
                self._stamp_track(x1, y1, x2, y2, li, nc, w)

    def _stamp_track(self, x1, y1, x2, y2, li, nc, w):
        dist = math.hypot(x2 - x1, y2 - y1)
        steps = max(1, int(math.ceil(dist / (GRID * 0.7))))
        tr_r = w * 0.5 + TRK_W * 0.5 + CLR + 0.015
        vr = w * 0.5 + VIA_D * 0.5 + CLR + 0.03
        for i in range(steps + 1):
            f = i / steps
            cx, cy = x1 + (x2 - x1) * f, y1 + (y2 - y1) * f
            self._stamp_rect(self.occ[li], cx - tr_r, cy - tr_r, cx + tr_r, cy + tr_r, nc)
            self._stamp_rect(self.via_blk, cx - vr, cy - vr, cx + vr, cy + vr, nc)

    def seg_clear(self, x1, y1, x2, y2, li, nc, w=TRK_W):
        dist = math.hypot(x2 - x1, y2 - y1)
        n_pts = max(2, int(math.ceil(dist / 0.10)) + 1)
        pts = [(x1 + (x2 - x1) * (i / (n_pts - 1)), y1 + (y2 - y1) * (i / (n_pts - 1))) for i in range(n_pts)]
        min_x, max_x = min(x1, x2) - 2.0, max(x1, x2) + 2.0
        min_y, max_y = min(y1, y2) - 2.0, max(y1, y2) + 2.0

        dp = w * 0.5 + CLR
        dp2 = dp * dp
        for px, py, hx, hy, lmask, pnc in self.pad_list:
            if pnc == nc or not (lmask & (1 << li)): continue
            if px + hx < min_x or px - hx > max_x or py + hy < min_y or py - hy > max_y: continue
            for cx, cy in pts:
                dx = max(0.0, abs(cx - px) - hx)
                dy = max(0.0, abs(cy - py) - hy)
                if dx * dx + dy * dy < dp2: return False

        dv = w * 0.5 + VIA_D * 0.5 + CLR
        dv2 = dv * dv
        for vx, vy, vnc in self.via_list:
            if vnc == nc: continue
            if vx < min_x or vx > max_x or vy < min_y or vy > max_y: continue
            for cx, cy in pts:
                if (cx - vx)**2 + (cy - vy)**2 < dv2: return False

        for tx1, ty1, tx2, ty2, tw, tnc in self.track_list[li]:
            if tnc == nc: continue
            if max(tx1, tx2) < min_x or min(tx1, tx2) > max_x or max(ty1, ty2) < min_y or min(ty1, ty2) > max_y: continue
            dt = w * 0.5 + tw * 0.5 + CLR
            dt2 = dt * dt
            dx_t, dy_t = tx2 - tx1, ty2 - ty1
            l2 = dx_t * dx_t + dy_t * dy_t
            for cx, cy in pts:
                t = 0.0 if l2 < 1e-12 else max(0.0, min(1.0, ((cx - tx1) * dx_t + (cy - ty1) * dy_t) / l2))
                if (cx - (tx1 + t * dx_t))**2 + (cy - (ty1 + t * dy_t))**2 < dt2:
                    return False
        return True

    def add_via(self, x, y, nc):
        v = pcbnew.PCB_VIA(self.board)
        v.SetPosition(vec(x, y))
        v.SetWidth(pcbnew.F_Cu, mm(VIA_D))
        v.SetDrill(mm(VIA_DRILL))
        v.SetViaType(pcbnew.VIATYPE_THROUGH)
        v.SetNetCode(nc)
        self.board.Add(v)
        self.via_list.append((x, y, nc))
        tr_r = VIA_D * 0.5 + TRK_W * 0.5 + CLR + 0.02
        vr = VIA_D + CLR + 0.04
        for li in (0, 1):
            self._stamp_rect(self.occ[li], x - tr_r, y - tr_r, x + tr_r, y + tr_r, nc)
        self._stamp_rect(self.via_blk, x - vr, y - vr, x + vr, y + vr, nc)
        self._stamp_drill(x, y, 0.82)

    def add_track(self, x1, y1, x2, y2, li, nc, w=TRK_W):
        if abs(x1 - x2) < 1e-4 and abs(y1 - y2) < 1e-4: return
        t = pcbnew.PCB_TRACK(self.board)
        t.SetStart(vec(x1, y1))
        t.SetEnd(vec(x2, y2))
        t.SetWidth(mm(w))
        t.SetLayer(pcbnew.F_Cu if li == 0 else pcbnew.B_Cu)
        t.SetNetCode(nc)
        self.board.Add(t)
        self.track_list[li].append((x1, y1, x2, y2, w, nc))
        self._stamp_track(x1, y1, x2, y2, li, nc, w)

    def pocket_open(self, gx, gy, li, nc, min_cells=45):
        """Quick BFS verifying (gx, gy, li) isn't trapped in a tiny dead-end pocket."""
        occ = self.occ[li]
        seen = {(gx, gy)}
        q = [(gx, gy)]
        idx = 0
        while idx < len(q) and len(seen) < min_cells:
            x, y = q[idx]; idx += 1
            for dx, dy in ((1,0),(-1,0),(0,1),(0,-1)):
                nx, ny = x + dx, y + dy
                if 8 <= nx < NX - 8 and 8 <= ny < NY - 8 and (nx, ny) not in seen:
                    if occ[ny, nx] in (0, nc):
                        seen.add((nx, ny))
                        q.append((nx, ny))
        return len(seen) >= min_cells

    def find_escape(self, px, py, nc, li=0, need_via=False, max_rad=65):
        gx0, gy0 = gx_of(px), gy_of(py)
        for rad in range(1, max_rad):
            cands = []
            for dy in range(-rad, rad + 1):
                for dx in range(-rad, rad + 1):
                    if abs(dx) != rad and abs(dy) != rad: continue
                    gx, gy = gx0 + dx, gy0 + dy
                    if not (8 <= gx < NX - 8 and 8 <= gy < NY - 8): continue
                    if need_via:
                        if self.drill_blk[gy, gx]: continue
                        if self.via_blk[gy, gx] not in (0, nc): continue
                        if self.occ[0, gy, gx] not in (0, nc) or self.occ[1, gy, gx] not in (0, nc): continue
                    else:
                        if self.occ[li, gy, gx] not in (0, nc): continue
                    cands.append((dx*dx + dy*dy, gx, gy))
            cands.sort()
            for _, gx, gy in cands:
                cx, cy = gx * GRID, gy * GRID
                if not need_via and not self.pocket_open(gx, gy, li, nc):
                    continue
                if self.seg_clear(px, py, cx, cy, li, nc):
                    return (gx, gy, cx, cy, [(px, py, cx, cy)])
                if self.seg_clear(px, py, cx, py, li, nc) and self.seg_clear(cx, py, cx, cy, li, nc):
                    return (gx, gy, cx, cy, [(px, py, cx, py), (cx, py, cx, cy)])
                if self.seg_clear(px, py, px, cy, li, nc) and self.seg_clear(px, cy, cx, cy, li, nc):
                    return (gx, gy, cx, cy, [(px, py, px, cy), (px, cy, cx, cy)])
        return None

    def astar(self, sx, sy, sl, tx, ty, tl, nc):
        occ0, occ1, vblk, dblk = self.occ[0], self.occ[1], self.via_blk, self.drill_blk
        start = (sl, sx, sy)
        g_score = {start: 0}
        parent = {}
        pq = [(int((abs(tx - sx) + abs(ty - sy)) * 14), 0, sl, sx, sy)]
        visited = set()
        nodes = 0
        while pq and nodes < 250000:
            f, g, l, x, y = heapq.heappop(pq)
            st = (l, x, y)
            if st in visited: continue
            visited.add(st)
            nodes += 1
            if x == tx and y == ty and l == tl:
                path = [st]
                while st in parent:
                    st = parent[st]
                    path.append(st)
                path.reverse()
                return path
            occl = occ0 if l == 0 else occ1
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, ny = x + dx, y + dy
                if not (8 <= nx < NX - 8 and 8 <= ny < NY - 8): continue
                nst = (l, nx, ny)
                if nst in visited: continue
                if not (nx == tx and ny == ty and l == tl):
                    if occl[ny, nx] not in (0, nc): continue
                ng = g + (10 if l == 1 else 14)
                if ng < g_score.get(nst, 10**9):
                    g_score[nst] = ng
                    parent[nst] = st
                    heapq.heappush(pq, (ng + (abs(tx - nx) + abs(ty - ny)) * 14, ng, l, nx, ny))
            nl = 1 - l
            nst = (nl, x, y)
            if nst not in visited and not dblk[y, x] and vblk[y, x] in (0, nc):
                if (occ1 if l == 0 else occ0)[y, x] in (0, nc):
                    ng = g + 25
                    if ng < g_score.get(nst, 10**9):
                        g_score[nst] = ng
                        parent[nst] = st
                        heapq.heappush(pq, (ng + (abs(tx - x) + abs(ty - y)) * 14, ng, nl, x, y))
        return None

    def commit(self, path, nc):
        i = 0
        while i < len(path) - 1:
            l1, x1, y1 = path[i]
            l2, x2, y2 = path[i + 1]
            if l1 != l2:
                self.add_via(x1 * GRID, y1 * GRID, nc)
                i += 1
                continue
            dx, dy = x2 - x1, y2 - y1
            j = i + 1
            while j + 1 < len(path):
                ln, xn, yn = path[j + 1]
                if ln == l1 and (xn - path[j][1]) == dx and (yn - path[j][2]) == dy:
                    j += 1
                else:
                    break
            self.add_track(x1 * GRID, y1 * GRID, path[j][1] * GRID, path[j][2] * GRID, l1, nc, w=TRK_W)
            i = j

def main():
    t0 = time.time()
    board = pcbnew.LoadBoard(PCB_PATH)
    with open(DRC_JSON) as f:
        drc = json.load(f)
    unconn = drc.get("unconnected_items", [])
    print(f"Loaded {len(unconn)} unconnected items to finish...")
    if not unconn:
        return

    fr = FineRouter(board)
    net_map = {ni.GetNetname(): ni.GetNetCode() for ni in board.GetNetInfo().NetsByNetcode().values()}

    import re
    fixed = 0
    for item in unconn:
        its = item.get("items", [])
        if len(its) < 2: continue
        d1, d2 = its[0]["description"], its[1]["description"]
        p1, p2 = its[0]["pos"], its[1]["pos"]
        m = re.search(r'\[([^\]]+)\]', d1)
        if not m: continue
        nname = m.group(1)
        nc = net_map.get(nname, 0)
        if nc <= 0: continue

        x1, y1 = p1["x"], p1["y"]
        x2, y2 = p2["x"], p2["y"]
        l1 = 1 if ("on B.Cu" in d1 or "PTH pad" in d1) else 0
        l2 = 1 if ("on B.Cu" in d2 or "PTH pad" in d2) else 0

        # Special fast path for GND SMD pad: just drop a fine-grid via straight to In1.Cu!
        if nname == "GND":
            # Find which endpoint is the SMD pad (not Via/PTH)
            for desc, (px, py), li in ((d1, (x1, y1), l1), (d2, (x2, y2), l2)):
                if "Pad " in desc and "PTH" not in desc:
                    esc = fr.find_escape(px, py, nc, li=0, need_via=True, max_rad=40)
                    if esc:
                        for sx1, sy1, sx2, sy2 in esc[4]:
                            fr.add_track(sx1, sy1, sx2, sy2, 0, nc)
                        fr.add_via(esc[2], esc[3], nc)
                        print(f"  FIXED GND via: {desc} -> ({esc[2]:.2f}, {esc[3]:.2f})")
                        fixed += 1
                        break
            else:
                # Try direct fine A* between the two GND items
                e1 = fr.find_escape(x1, y1, nc, li=l1, need_via=False, max_rad=40)
                e2 = fr.find_escape(x2, y2, nc, li=l2, need_via=False, max_rad=40)
                if e1 and e2:
                    path = fr.astar(e1[0], e1[1], l1, e2[0], e2[1], l2, nc)
                    if path:
                        for sx1, sy1, sx2, sy2 in e1[4]: fr.add_track(sx1, sy1, sx2, sy2, l1, nc)
                        for sx1, sy1, sx2, sy2 in e2[4]: fr.add_track(sx1, sy1, sx2, sy2, l2, nc)
                        fr.commit(path, nc)
                        print(f"  FIXED GND route: {d1} <-> {d2}")
                        fixed += 1
            continue

        # General signal/power pair on fine 0.125 mm grid!
        if fr.seg_clear(x1, y1, x2, y2, l1, nc) and l1 == l2:
            fr.add_track(x1, y1, x2, y2, l1, nc)
            print(f"  FIXED direct: [{nname}]")
            fixed += 1
            continue

        e1 = fr.find_escape(x1, y1, nc, li=l1, need_via=False, max_rad=65)
        via1 = False
        if e1 is None and l1 == 0:
            e1 = fr.find_escape(x1, y1, nc, li=0, need_via=True, max_rad=65)
            via1 = e1 is not None
        e2 = fr.find_escape(x2, y2, nc, li=l2, need_via=False, max_rad=65)
        via2 = False
        if e2 is None and l2 == 0:
            e2 = fr.find_escape(x2, y2, nc, li=0, need_via=True, max_rad=65)
            via2 = e2 is not None
        if e1 and e2:
            sl = 1 if via1 else l1
            tl = 1 if via2 else l2
            path = fr.astar(e1[0], e1[1], sl, e2[0], e2[1], tl, nc)
            if path:
                for sx1, sy1, sx2, sy2 in e1[4]: fr.add_track(sx1, sy1, sx2, sy2, l1, nc)
                if via1: fr.add_via(e1[2], e1[3], nc)
                for sx1, sy1, sx2, sy2 in e2[4]: fr.add_track(sx1, sy1, sx2, sy2, l2, nc)
                if via2: fr.add_via(e2[2], e2[3], nc)
                fr.commit(path, nc)
                print(f"  FIXED fine A*: [{nname}] {d1[:32]} <-> {d2[:32]}")
                fixed += 1
                continue
        print(f"  STILL OPEN: [{nname}] {d1[:32]} <-> {d2[:32]}")

    print(f"Fixed {fixed}/{len(unconn)} items in {time.time()-t0:.1f}s. Re-filling zones...")
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB_PATH, board)

if __name__ == "__main__":
    main()
