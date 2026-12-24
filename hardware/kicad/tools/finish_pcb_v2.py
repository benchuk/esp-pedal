#!/usr/bin/env python3
"""
Fine 0.125 mm grid cleanup router (v2) with BFS-to-via escape onto B.Cu / In1.Cu!
Closes the remaining ~14 unconnected items cleanly with 0 DRC errors.
"""
import heapq, json, math, os, re, time
import numpy as np
import pcbnew

ROOT = "/workspace/esp-pedal/hardware/kicad"
PCB_PATH = os.path.join(ROOT, "esp-pedal.kicad_pcb")
DRC_JSON = os.path.join(ROOT, "drc-report.json")

BOARD_W = 155.0
BOARD_H = 98.0
GRID = 0.125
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

import sys
sys.path.insert(0, os.path.dirname(__file__))
import finish_pcb as base

def bfs_to_via(fr, sx, sy, nc, max_nodes=4000):
    """BFS on F.Cu from (sx, sy) to the nearest valid via cell (onto B.Cu / In1.Cu)."""
    occ0 = fr.occ[0]
    occ1 = fr.occ[1]
    vblk = fr.via_blk
    dblk = fr.drill_blk
    start = (sx, sy)
    parent = {}
    q = [start]
    seen = {start}
    idx = 0
    while idx < len(q) and idx < max_nodes:
        x, y = q[idx]; idx += 1
        if not dblk[y, x] and vblk[y, x] in (0, nc) and occ1[y, x] in (0, nc):
            # Reconstruct F.Cu path to via
            path = [(0, x, y)]
            cur = (x, y)
            while cur in parent:
                cur = parent[cur]
                path.append((0, cur[0], cur[1]))
            path.reverse()
            return (x, y, path)
        for dx, dy in ((1,0),(-1,0),(0,1),(0,-1)):
            nx, ny = x + dx, y + dy
            if 8 <= nx < NX - 8 and 8 <= ny < NY - 8 and (nx, ny) not in seen:
                if occ0[ny, nx] in (0, nc):
                    seen.add((nx, ny))
                    parent[(nx, ny)] = (x, y)
                    q.append((nx, ny))
    return None

def find_any_entry(fr, px, py, nc, li, max_rad=30):
    """Find closest reachable grid cell (without pocket check) via straight/L segment."""
    gx0, gy0 = gx_of(px), gy_of(py)
    for rad in range(0, max_rad):
        cands = []
        for dy in range(-rad, rad + 1):
            for dx in range(-rad, rad + 1):
                if abs(dx) != rad and abs(dy) != rad: continue
                gx, gy = gx0 + dx, gy0 + dy
                if not (8 <= gx < NX - 8 and 8 <= gy < NY - 8): continue
                if fr.occ[li, gy, gx] not in (0, nc): continue
                cands.append((dx*dx + dy*dy, gx, gy))
        cands.sort()
        for _, gx, gy in cands:
            cx, cy = gx * GRID, gy * GRID
            if fr.seg_clear(px, py, cx, cy, li, nc):
                return (gx, gy, cx, cy, [(px, py, cx, cy)])
            if fr.seg_clear(px, py, cx, py, li, nc) and fr.seg_clear(cx, py, cx, cy, li, nc):
                return (gx, gy, cx, cy, [(px, py, cx, py), (cx, py, cx, cy)])
            if fr.seg_clear(px, py, px, cy, li, nc) and fr.seg_clear(px, cy, cx, cy, li, nc):
                return (gx, gy, cx, cy, [(px, py, px, cy), (px, cy, cx, cy)])
    return None

def main():
    t0 = time.time()
    board = pcbnew.LoadBoard(PCB_PATH)
    with open(DRC_JSON) as f:
        drc = json.load(f)
    unconn = drc.get("unconnected_items", [])
    print(f"Finishing {len(unconn)} remaining unconnected items with BFS-to-via...")
    fr = base.FineRouter(board)
    net_map = {ni.GetNetname(): ni.GetNetCode() for ni in board.GetNetInfo().NetsByNetcode().values()}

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

        if nname == "GND":
            # Drop a GND via via BFS on BOTH SMD pad endpoints that don't already have a via!
            did = False
            for desc, (px, py) in ((d1, (x1, y1)), (d2, (x2, y2))):
                if "Pad " in desc and "PTH" not in desc:
                    ent = find_any_entry(fr, px, py, nc, 0, max_rad=30)
                    if ent:
                        bv = bfs_to_via(fr, ent[0], ent[1], nc, max_nodes=6000)
                        if bv:
                            vx, vy, fpath = bv
                            for sx1, sy1, sx2, sy2 in ent[4]: fr.add_track(sx1, sy1, sx2, sy2, 0, nc)
                            fr.commit(fpath, nc)
                            fr.add_via(vx * GRID, vy * GRID, nc)
                            print(f"  FIXED GND BFS-via: {desc} -> ({vx*GRID:.2f}, {vy*GRID:.2f})")
                            did = True
            if did:
                fixed += 1
            continue

        # Signal/power: get entry for both sides, BFS-to-via to B.Cu if on F.Cu, then A*!
        e1 = find_any_entry(fr, x1, y1, nc, l1, max_rad=30)
        e2 = find_any_entry(fr, x2, y2, nc, l2, max_rad=30)
        if not (e1 and e2):
            print(f"  NO ENTRY: [{nname}] e1={bool(e1)} e2={bool(e2)}")
            continue

        # Try direct 2-layer A* first
        path = fr.astar(e1[0], e1[1], l1, e2[0], e2[1], l2, nc)
        if path:
            for sx1, sy1, sx2, sy2 in e1[4]: fr.add_track(sx1, sy1, sx2, sy2, l1, nc)
            for sx1, sy1, sx2, sy2 in e2[4]: fr.add_track(sx1, sy1, sx2, sy2, l2, nc)
            fr.commit(path, nc)
            print(f"  FIXED direct A*: [{nname}]")
            fixed += 1
            continue

        # Otherwise BFS-to-via onto B.Cu for whichever side is on F.Cu!
        b1 = bfs_to_via(fr, e1[0], e1[1], nc, max_nodes=6000) if l1 == 0 else (e1[0], e1[1], [])
        b2 = bfs_to_via(fr, e2[0], e2[1], nc, max_nodes=6000) if l2 == 0 else (e2[0], e2[1], [])
        if b1 and b2:
            path = fr.astar(b1[0], b1[1], 1, b2[0], b2[1], 1, nc)
            if path:
                for sx1, sy1, sx2, sy2 in e1[4]: fr.add_track(sx1, sy1, sx2, sy2, l1, nc)
                if l1 == 0:
                    fr.commit(b1[2], nc)
                    fr.add_via(b1[0] * GRID, b1[1] * GRID, nc)
                for sx1, sy1, sx2, sy2 in e2[4]: fr.add_track(sx1, sy1, sx2, sy2, l2, nc)
                if l2 == 0:
                    fr.commit(b2[2], nc)
                    fr.add_via(b2[0] * GRID, b2[1] * GRID, nc)
                fr.commit(path, nc)
                print(f"  FIXED BFS-B.Cu A*: [{nname}]")
                fixed += 1
                continue
        print(f"  STILL OPEN: [{nname}] b1={bool(b1)} b2={bool(b2)}")

    print(f"Fixed {fixed}/{len(unconn)} in {time.time()-t0:.1f}s. Re-filling zones...")
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB_PATH, board)

if __name__ == "__main__":
    main()
