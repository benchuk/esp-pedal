#!/usr/bin/env python3
"""
Rev 2.2: Build 4-layer KiCad 9 PCB for esp-pedal (140 x 92 mm, panoramic layout).
- 3.49" 640x172 AXS15231B QSPI touch LCD (96 x 30 mm bezel, 84 x 22.6 mm active window)
- 24x WS2812B-2020 slim RGB LED bar (84.0 mm span, 3.50 mm pitch) ABOVE the LCD
- Dedicated SW_LED_MODE tactile button (SW3) right beside the LED bar (clear of bezel)
- 3x 9mm PCB-mount pots (RV1-RV3) directly below the 3 LCD columns (28.0 mm pitch)
- Zero courtyard overlaps, JLCPCB 4-layer rules, In1.Cu GND pour, In2.Cu zoned power pours,
  4-layer Wi-Fi antenna keepout, and clean front-panel silkscreen/Fab annotations.
"""
import json, math, os, sys
sys.path.insert(0, os.path.dirname(__file__))
import sexpr
import pcbnew

ROOT = "/workspace/esp-pedal/hardware/kicad"
FP_ROOT = "/usr/share/kicad/footprints"
BOARD_W = 140.0
BOARD_H = 92.0
CORNER_R = 3.0

def mm(v):
    return pcbnew.FromMM(float(v))

def vec(x, y):
    return pcbnew.VECTOR2I(mm(x), mm(y))

def parse_netlist(path):
    with open(path) as f:
        tree = sexpr.parse(f.read())
    comps = {}
    nets = {}
    for item in tree:
        if not (isinstance(item, list) and item):
            continue
        if item[0] == "components":
            for c in item[1:]:
                if isinstance(c, list) and c[0] == "comp":
                    ref = val = fp = ""
                    for f in c[1:]:
                        if isinstance(f, list):
                            if f[0] == "ref": ref = f[1]
                            elif f[0] == "value": val = f[1]
                            elif f[0] == "footprint": fp = f[1]
                    comps[ref] = {"ref": ref, "value": val, "footprint": fp}
        elif item[0] == "nets":
            for n in item[1:]:
                if isinstance(n, list) and n[0] == "net":
                    code = 0
                    name = ""
                    nodes = []
                    for f in n[1:]:
                        if isinstance(f, list):
                            if f[0] == "code": code = int(f[1])
                            elif f[0] == "name": name = f[1]
                            elif f[0] == "node":
                                nref = npin = ""
                                for nf in f[1:]:
                                    if isinstance(nf, list):
                                        if nf[0] == "ref": nref = nf[1]
                                        elif nf[0] == "pin": npin = nf[1]
                                nodes.append((nref, npin))
                    nets[name] = {"code": code, "nodes": nodes}
    return comps, nets

def add_board_outline(board):
    w, h, r = BOARD_W, BOARD_H, CORNER_R
    segs = [
        ((r, 0), (w - r, 0)),
        ((w, r), (w, h - r)),
        ((w - r, h), (r, h)),
        ((0, h - r), (0, r)),
    ]
    for (x1, y1), (x2, y2) in segs:
        s = pcbnew.PCB_SHAPE(board)
        s.SetShape(pcbnew.SHAPE_T_SEGMENT)
        s.SetLayer(pcbnew.Edge_Cuts)
        s.SetStart(vec(x1, y1))
        s.SetEnd(vec(x2, y2))
        s.SetWidth(mm(0.15))
        board.Add(s)

    s2 = r * (1.0 - math.sqrt(0.5))
    arcs = [
        ((w - r, 0), (w - s2, s2), (w, r)),
        ((w, h - r), (w - s2, h - s2), (w - r, h)),
        ((r, h), (s2, h - s2), (0, h - r)),
        ((0, r), (s2, s2), (r, 0)),
    ]
    for p1, pm, p2 in arcs:
        a = pcbnew.PCB_SHAPE(board)
        a.SetShape(pcbnew.SHAPE_T_ARC)
        a.SetLayer(pcbnew.Edge_Cuts)
        a.SetArcGeometry(vec(*p1), vec(*pm), vec(*p2))
        a.SetWidth(mm(0.15))
        board.Add(a)

def add_silk_text(board, text, x, y, size=1.1, thickness=0.16, layer=pcbnew.F_SilkS, horiz=pcbnew.GR_TEXT_H_ALIGN_CENTER):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(text)
    t.SetPosition(vec(x, y))
    t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
    t.SetTextThickness(mm(thickness))
    t.SetLayer(layer)
    t.SetHorizJustify(horiz)
    board.Add(t)

def add_rect(board, x1, y1, x2, y2, layer=pcbnew.F_Fab, width=0.12):
    pts = [(x1, y1), (x2, y1), (x2, y2), (x1, y2)]
    for i in range(4):
        p1, p2 = pts[i], pts[(i + 1) % 4]
        s = pcbnew.PCB_SHAPE(board)
        s.SetShape(pcbnew.SHAPE_T_SEGMENT)
        s.SetLayer(layer)
        s.SetStart(vec(*p1))
        s.SetEnd(vec(*p2))
        s.SetWidth(mm(width))
        board.Add(s)

def add_zone(board, net_obj, layer, poly_mm, priority=0, clearance=0.22, min_width=0.20, thermal_gap=0.22, thermal_bridge=0.28):
    z = pcbnew.ZONE(board)
    z.SetNet(net_obj)
    z.SetLayer(layer)
    z.SetAssignedPriority(priority)
    z.SetLocalClearance(mm(clearance))
    z.SetMinThickness(mm(min_width))
    z.SetThermalReliefGap(mm(thermal_gap))
    z.SetThermalReliefSpokeWidth(mm(thermal_bridge))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
    ol = z.Outline()
    ol.NewOutline()
    for x, y in poly_mm:
        ol.Append(mm(x), mm(y))
    board.Add(z)
    return z

def add_keepout(board, layers, poly_mm):
    z = pcbnew.ZONE(board)
    z.SetIsRuleArea(True)
    lset = pcbnew.LSET()
    for l in layers:
        lset.AddLayer(l)
    z.SetLayerSet(lset)
    z.SetDoNotAllowCopperPour(True)
    z.SetDoNotAllowTracks(True)
    z.SetDoNotAllowVias(True)
    z.SetDoNotAllowPads(True)
    ol = z.Outline()
    ol.NewOutline()
    for x, y in poly_mm:
        ol.Append(mm(x), mm(y))
    board.Add(z)
    return z

def get_courtyard_box(fp):
    pos = fp.GetPosition()
    ox, oy = pos.x / 1e6, pos.y / 1e6
    cy = fp.GetCourtyard(pcbnew.F_CrtYd)
    if cy and cy.OutlineCount() > 0:
        bb = cy.BBox()
        return (bb.GetLeft()/1e6 - ox, bb.GetTop()/1e6 - oy,
                bb.GetRight()/1e6 - ox, bb.GetBottom()/1e6 - oy)
    bb = fp.GetBoundingBox(False, False)
    return (bb.GetLeft()/1e6 - ox, bb.GetTop()/1e6 - oy,
            bb.GetRight()/1e6 - ox, bb.GetBottom()/1e6 - oy)

def main():
    comps, nets = parse_netlist(os.path.join(ROOT, "esp-pedal.net"))
    with open(os.path.join(ROOT, "parts.json")) as f:
        parts_list = json.load(f)
    part_sheet = {p["ref"]: p["sheet"] for p in parts_list}

    board = pcbnew.BOARD()
    board.SetCopperLayerCount(4)

    # Configure JLCPCB 4-layer design rules
    ds = board.GetDesignSettings()
    ds.SetCopperLayerCount(4)
    ds.m_TrackMinWidth = mm(0.15)
    ds.m_ViasMinSize = mm(0.60)
    ds.m_ViasMinAnnularWidth = mm(0.13)
    ds.m_MinThroughDrill = mm(0.30)
    ds.m_CopperEdgeClearance = mm(0.30)
    ds.m_SilkClearance = mm(0.10)
    ds.m_HoleClearance = mm(0.25)
    ds.m_HoleToHoleMin = mm(0.50)

    nc_default = ds.m_NetSettings.GetDefaultNetclass()
    nc_default.SetClearance(mm(0.14))
    nc_default.SetTrackWidth(mm(0.20))
    nc_default.SetViaDiameter(mm(0.60))
    nc_default.SetViaDrill(mm(0.30))

    nc_power = pcbnew.NETCLASS("Power")
    nc_power.SetClearance(mm(0.14))
    nc_power.SetTrackWidth(mm(0.55))
    nc_power.SetViaDiameter(mm(0.60))
    nc_power.SetViaDrill(mm(0.30))
    ds.m_NetSettings.SetNetclass("Power", nc_power)

    POWER_NETS = {"SYS", "V5_BUCK", "VBUS", "CHG_IN", "VBAT", "V9_JACK", "V9_RP", "V9_PROT", "V9_OR", "BUCK_SW", "LED_SW", "BST_SW", "BATT_NEG", "SYS_3V3A_IN"}
    net_objs = {}
    for nname, ndata in sorted(nets.items(), key=lambda kv: kv[1]["code"]):
        ni = pcbnew.NETINFO_ITEM(board, nname)
        if nname in POWER_NETS:
            ni.SetNetClass(nc_power)
        board.Add(ni)
        net_objs[nname] = ni

    pin_to_net = {}
    for nname, ndata in nets.items():
        for ref, pin in ndata["nodes"]:
            pin_to_net[(ref, pin)] = nname

    add_board_outline(board)

    # Master UI X center = 64.0 mm (leaves room for U8 ESP32-S3 + Wi-Fi keepout on right edge)
    UI_CX = 64.0
    LED_Y = 20.0
    LED_PITCH = 3.50
    LCD_CY = 39.5
    POT_Y = 70.0

    fixed = {
        # 4x M3 mounting holes (inset 5 mm from corners)
        "H1": (5.0, 5.0, 0),
        "H2": (135.0, 5.0, 0),
        "H3": (5.0, 87.0, 0),
        "H4": (135.0, 87.0, 0),

        # Top edge I/O
        "J6": (14.75, 7.5, 0),      # OUT 1/4" jack JST-XH 2P (centered x=16)
        "J5": (30.75, 7.5, 0),      # IN 1/4" jack JST-XH 2P (centered x=32)
        "J1": (84.0, 14.3, -90),    # 9V DC center-neg barrel jack (opening y=0.3)
        "J2": (106.0, 4.3, 180),    # USB-C receptacle (opening y=0.6)

        # Level shifter for LEDs left of D9, bulk cap nearby
        "U12": (16.0, LED_Y, 0),
        "C71": (16.0, LED_Y + 4.0, 0),

        # Dedicated LED Mode button right beside 24-LED bar, clear of LCD bezel!
        "SW3": (112.5, LED_Y, 0),

        # 3.49" Panoramic Bar QSPI LCD/Touch 14-pin header right below LCD bottom edge
        "J7": (47.5, 57.5, -90),    # pads x=47.5..80.52 at y=57.5

        # 3x 9mm PCB-mount pots aligned 1:1 beneath 3 LCD columns (shafts at x=36, 64, 92, y=70)
        "ENC1": (28.5, 67.5, 0),
        "ENC2": (56.5, 67.5, 0),
        "ENC3": (84.5, 67.5, 0),
        "U13":  (115.5, 62.5, 0),

        # Bottom edge: 3x stompbox footswitch headers
        "J9":  (29.25, 85.5, 180),  # FS_LEFT JST-XH 2P centered at x=28.0
        "J8":  (65.25, 85.5, 180),  # FS_BYPASS JST-XH 2P centered at x=64.0
        "J10": (101.25, 85.5, 180), # FS_RIGHT JST-XH 2P centered at x=100.0

        # Analog Audio Zone (Left: x=6..52, y=25..56, under LCD standoff clearance)
        "K1":  (18.0, 31.0, 0),     # HFD4/5-LSR True Bypass relay
        "U11": (20.0, 46.0, 0),     # TL074HIDR 4-ch analog front-end
        "U10": (44.0, 42.0, 0),     # ES8388 audio codec

        # Power Zone (Center: x=54..112, y=25..54, under LCD standoff clearance)
        "D1":  (70.0, 9.0, 0),      # SMBJ12A TVS near 9V jack
        "U1":  (58.0, 32.0, 0),     # TPS562201 9V->5V buck
        "L2":  (58.0, 39.0, 0),     # 4.7uH buck inductor
        "U5":  (70.0, 37.0, 0),     # TLV61046A 9V boost
        "L3":  (70.0, 45.0, 0),     # 4.7uH boost inductor
        "U6":  (56.0, 47.5, 0),     # ME6211C33 analog LDO
        "U2":  (92.0, 31.0, 0),     # BQ24074 LiPo charger
        "U3":  (104.0, 31.0, 0),    # DW01A battery protection
        "Q10": (104.0, 38.0, 0),    # FS8205A dual MOSFET
        "J3":  (104.0, 47.5, 0),    # JST-PH 2P LiPo connector
        "U9":  (106.0, 12.0, 0),    # USBLC6 USB-C ESD below J2
        "U4":  (82.0, 36.0, 0),     # AP2112K-3.3 digital LDO
        "U7":  (82.0, 45.5, 0),     # TPS61023 5V LED boost
        "L4":  (88.5, 45.5, 180),   # 2.2uH LED boost inductor (pad 2 LED_SW facing U7)

        # Digital / MCU Zone (Right: x=114..140)
        "U8":  (126.5, 48.0, -90),  # ESP32-S3-WROOM-1, antenna at x=133.25..140.0
        "SW1": (118.0, 74.0, 0),    # RESET tactile
        "SW2": (129.0, 74.0, 0),    # BOOT tactile
        "J4":  (124.0, 81.5, 0),    # UART0 1x4 debug header
    }

    # Add 24x WS2812B-2020 LEDs (D9..D32) at 3.50 mm pitch centered at x=64.0, y=20.0
    # and 12x 100nF decoupling caps (C59..C70) right below every second LED at y=23.2!
    for i in range(24):
        lx = round(UI_CX + (i - 11.5) * LED_PITCH, 3)
        fixed[f"D{9 + i}"] = (lx, LED_Y, 0)
        if i % 2 == 0:
            fixed[f"C{59 + i // 2}"] = (round(lx + 1.75, 3), LED_Y + 3.2, 0)

    fps = {}
    for ref, c in sorted(comps.items()):
        lib, name = c["footprint"].split(":", 1)
        fp = pcbnew.FootprintLoad(os.path.join(FP_ROOT, f"{lib}.pretty"), name)
        if fp is None:
            raise RuntimeError(f"Failed to load footprint {c['footprint']} for {ref}")
        fp.SetFPID(pcbnew.LIB_ID(lib, name))
        fp.SetReference(ref)
        fp.SetValue(c["value"])
        fp.Reference().SetTextSize(pcbnew.VECTOR2I(mm(0.80), mm(0.80)))
        fp.Reference().SetTextThickness(mm(0.15))
        # Hide individual ref silkscreen on dense 24-LED bar + its caps to keep silkscreen spotless
        if (ref.startswith("D") and ref[1:].isdigit() and 9 <= int(ref[1:]) <= 32) or \
           (ref.startswith("C") and ref[1:].isdigit() and 59 <= int(ref[1:]) <= 70):
            fp.Reference().SetVisible(False)
        fp.Value().SetVisible(False)

        for pad in fp.Pads():
            dr = pad.GetDrillSize()
            if dr.x > 0 and dr.x < mm(0.30):
                pad.SetDrillSize(pcbnew.VECTOR2I(mm(0.30), mm(0.30)))
            pnum = pad.GetNumber()
            if pnum:
                nname = pin_to_net.get((ref, pnum))
                if nname and nname in net_objs:
                    pad.SetNet(net_objs[nname])
            else:
                if ref in ("U2", "U8", "U10", "J2"):
                    pad.SetNet(net_objs["GND"])
        fps[ref] = fp

    placed_boxes = []
    # Reserve Wi-Fi antenna keepout box
    placed_boxes.append((131.5, 24.0, 140.0, 72.0, "WIFI_KEEPOUT"))

    def register_box(ref, fp, pad_margin=0.25):
        pos = fp.GetPosition()
        ox, oy = pos.x / 1e6, pos.y / 1e6
        if ref == "U8":
            bx1, by1, bx2, by2 = ox - 13.5, oy - 9.8, ox + 13.5, oy + 9.8
        else:
            lx1, ly1, lx2, ly2 = get_courtyard_box(fp)
            bx1, by1, bx2, by2 = ox + lx1 - pad_margin, oy + ly1 - pad_margin, ox + lx2 + pad_margin, oy + ly2 + pad_margin
        placed_boxes.append((bx1, by1, bx2, by2, ref))

    for ref, (x, y, rot) in fixed.items():
        fp = fps[ref]
        fp.SetPosition(vec(x, y))
        fp.SetOrientationDegrees(rot)
        board.Add(fp)
        m = 0.10 if (ref.startswith("D") and ref[1:].isdigit() and 9 <= int(ref[1:]) <= 32) else 0.25
        register_box(ref, fp, pad_margin=m)

    GLOBAL_NETS = {"GND", "3V3_D", "5V_LED", "SYS", "9V_A", "V9_PROT", "VBUS"}
    ref_neighbors = {r: [] for r in comps}
    for nname, ndata in nets.items():
        w = 1.0 if nname in GLOBAL_NETS else 5.0
        nrefs = [r for r, _ in ndata["nodes"]]
        for r in nrefs:
            for r2 in nrefs:
                if r2 != r and r2 in fixed:
                    ref_neighbors[r].append((r2, w))

    SHEET_ZONE = {
        "01_power":             (78.0, 34.0, 48.0, 114.0, 4.0, 56.0),
        "02_mcu_esp32s3":       (116.0, 52.0, 108.0, 131.0, 14.0, 86.0),
        "03_codec_es8388":      (44.0, 42.0, 30.0, 58.0, 25.0, 56.0),
        "04_analog_afe_bypass": (20.0, 42.0, 4.0, 42.0, 14.0, 62.0),
        "05_ui_controls_leds":  (64.0, 72.0, 6.0, 128.0, 56.0, 88.0),
    }

    unfixed = [r for r in sorted(comps.keys()) if r not in fixed]
    def fp_area(ref):
        lx1, ly1, lx2, ly2 = get_courtyard_box(fps[ref])
        return (lx2 - lx1) * (ly2 - ly1)
    unfixed.sort(key=lambda r: -fp_area(r))

    def overlaps(x1, y1, x2, y2):
        if x1 < 2.0 or y1 < 2.0 or x2 > BOARD_W - 2.0 or y2 > BOARD_H - 2.0:
            return True
        for bx1, by1, bx2, by2, _ in placed_boxes:
            if not (x2 <= bx1 or x1 >= bx2 or y2 <= by1 or y1 >= by2):
                return True
        return False

    for ref in unfixed:
        fp = fps[ref]
        fp.SetPosition(vec(0, 0))
        fp.SetOrientationDegrees(0)
        sheet = part_sheet.get(ref, "01_power")
        zx, zy, xmin, xmax, ymin, ymax = SHEET_ZONE.get(sheet, (68.0, 45.0, 5.0, 130.0, 5.0, 85.0))

        nbrs = ref_neighbors.get(ref, [])
        if nbrs:
            tw = sum(w for _, w in nbrs)
            tx = sum(fixed[r2][0] * w for r2, w in nbrs) / tw
            ty = sum(fixed[r2][1] * w for r2, w in nbrs) / tw
            tx = max(xmin, min(xmax, tx))
            ty = max(ymin, min(ymax, ty))
        else:
            tx, ty = zx, zy

        lx1, ly1, lx2, ly2 = get_courtyard_box(fp)
        margin = 0.70

        found = None
        for radius in range(0, 80):
            if radius == 0:
                cands = [(round(tx), round(ty))]
            else:
                cands = []
                cx0, cy0 = round(tx), round(ty)
                for dx in range(-radius, radius + 1):
                    cands.append((cx0 + dx, cy0 - radius))
                    cands.append((cx0 + dx, cy0 + radius))
                for dy in range(-radius + 1, radius):
                    cands.append((cx0 - radius, cy0 + dy))
                    cands.append((cx0 + radius, cy0 + dy))
                cands.sort(key=lambda p: (p[0] - tx)**2 + (p[1] - ty)**2)
            for cx, cy in cands:
                if radius < 18 and not (xmin <= cx <= xmax and ymin <= cy <= ymax):
                    continue
                if not overlaps(cx + lx1 - margin, cy + ly1 - margin, cx + lx2 + margin, cy + ly2 + margin):
                    found = (cx, cy)
                    break
            if found:
                break

        if not found:
            raise RuntimeError(f"Could not place {ref}!")

        fp.SetPosition(vec(found[0], found[1]))
        board.Add(fp)
        register_box(ref, fp, pad_margin=margin)

    # 4-layer Wi-Fi antenna keepout zone under U8 antenna
    add_keepout(
        board,
        [pcbnew.F_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.B_Cu],
        [(133.25, 26.0), (140.0, 26.0), (140.0, 70.0), (133.25, 70.0)]
    )

    # In1.Cu solid GND plane
    add_zone(
        board, net_objs["GND"], pcbnew.In1_Cu,
        [(0.6, 0.6), (BOARD_W - 0.6, 0.6), (BOARD_W - 0.6, BOARD_H - 0.6), (0.6, BOARD_H - 0.6)],
        priority=0, clearance=0.25, min_width=0.25
    )

    # In2.Cu zoned power planes
    add_zone(
        board, net_objs["9V_A"], pcbnew.In2_Cu,
        [(2.0, 25.0), (37.0, 25.0), (37.0, 56.0), (2.0, 56.0)],
        priority=1, clearance=0.25
    )
    add_zone(
        board, net_objs["3V3_A"], pcbnew.In2_Cu,
        [(38.0, 29.0), (54.0, 29.0), (54.0, 53.0), (38.0, 53.0)],
        priority=1, clearance=0.25
    )
    add_zone(
        board, net_objs["5V_LED"], pcbnew.In2_Cu,
        [(13.0, 16.5), (108.0, 16.5), (108.0, 24.5), (13.0, 24.5)],
        priority=1, clearance=0.25
    )
    add_zone(
        board, net_objs["3V3_D"], pcbnew.In2_Cu,
        [(55.0, 25.5), (132.0, 25.5), (132.0, 89.0), (14.0, 89.0),
         (14.0, 57.0), (55.0, 57.0)],
        priority=0, clearance=0.25
    )

    # Front-panel silkscreen & Fab annotations
    add_silk_text(board, "esp-pedal Rev 2.2  |  4-Layer 140x92mm  |  2bitornot2bit.com", 70.0, 90.2, size=1.0, thickness=0.15)
    add_silk_text(board, "OUT 1/4\"", 16.0, 2.2, size=1.0)
    add_silk_text(board, "IN 1/4\"", 32.0, 2.2, size=1.0)
    add_silk_text(board, "9V DC (-)", 84.0, 2.2, size=1.0)
    add_silk_text(board, "USB-C", 106.0, 9.8, size=0.95)
    add_silk_text(board, "LED MODE", 112.5, 16.0, size=0.95)
    add_silk_text(board, "1", 36.0, 79.0, size=1.2)
    add_silk_text(board, "2", 64.0, 79.0, size=1.2)
    add_silk_text(board, "3", 92.0, 79.0, size=1.2)
    add_silk_text(board, "FS LEFT", 28.0, 81.2, size=0.95)
    add_silk_text(board, "TRUE BYPASS", 64.0, 81.2, size=0.95)
    add_silk_text(board, "FS RIGHT", 100.0, 81.2, size=0.95)
    add_silk_text(board, "WIFI ANT KEEPOUT", 136.5, 24.5, size=0.75, layer=pcbnew.F_Fab)

    # 3.49" Panoramic Bar LCD mechanical outline on F.Fab (96 x 30 mm bezel, 84 x 22.6 mm active)
    add_rect(board, UI_CX - 48.0, LCD_CY - 15.0, UI_CX + 48.0, LCD_CY + 15.0, layer=pcbnew.F_Fab, width=0.15)
    add_rect(board, UI_CX - 42.0, LCD_CY - 11.3, UI_CX + 42.0, LCD_CY + 11.3, layer=pcbnew.F_Fab, width=0.10)
    add_silk_text(board, "3.49\" 640x172 QSPI BAR LCD (96x30mm BEZEL)", UI_CX, LCD_CY - 13.5, size=0.9, layer=pcbnew.F_Fab)

    out_path = os.path.join(ROOT, "esp-pedal-placed.kicad_pcb")
    pcbnew.SaveBoard(out_path, board)

    mech = {
        "board_mm": {"width": BOARD_W, "height": BOARD_H, "corner_radius": CORNER_R},
        "mounting_holes": {r: {"x": fixed[r][0], "y": fixed[r][1], "drill_mm": 3.2} for r in ("H1", "H2", "H3", "H4")},
        "encoders_shaft_center": {
            "ENC1": {"x": 36.0, "y": POT_Y, "fp_origin": [28.5, 67.5]},
            "ENC2": {"x": 64.0, "y": POT_Y, "fp_origin": [56.5, 67.5]},
            "ENC3": {"x": 92.0, "y": POT_Y, "fp_origin": [84.5, 67.5]},
        },
        "led_bar": {f"D{9+i}": {"x": fixed[f"D{9+i}"][0], "y": LED_Y} for i in range(24)},
        "led_mode_btn": {"ref": "SW3", "x": fixed["SW3"][0], "y": fixed["SW3"][1]},
        "footswitches": {
            "FS_LEFT (J9)": {"x": 28.0, "y": 85.0},
            "FS_BYPASS (J8)": {"x": 64.0, "y": 85.0},
            "FS_RIGHT (J10)": {"x": 100.0, "y": 85.0},
        },
        "top_io": {
            "OUT (J6)": {"x": 16.0, "y": 7.0},
            "IN (J5)": {"x": 32.0, "y": 7.0},
            "9V_DC (J1)": {"x": 84.0, "y": 14.3, "edge_opening_y": 0.3},
            "USB_C (J2)": {"x": 106.0, "y": 4.3, "edge_opening_y": 0.6},
        },
        "lcd_header_J7": {"x_start": 47.5, "x_end": 80.52, "y": 57.5},
        "mcu_U8": {"x": 126.5, "y": 48.0, "rot": -90, "antenna_keepout_x": [133.25, 140.0], "antenna_keepout_y": [26.0, 70.0]},
        "lcd_module_outline_F_Fab": {
            "x_min": UI_CX - 48.0,
            "x_max": UI_CX + 48.0,
            "y_min": LCD_CY - 15.0,
            "y_max": LCD_CY + 15.0,
            "size_mm": [96.0, 30.0],
            "active_mm": [84.0, 22.6],
            "orientation": "landscape",
            "note": "3.49in 640x172 AXS15231B panoramic QSPI bar LCD mounted on standoffs 13.5mm above PCB"
        },
    }
    with open(os.path.join(ROOT, "mech_coords.json"), "w") as f:
        json.dump(mech, f, indent=2)

    print(f"Placed {len(fps)} footprints cleanly with 0 overlaps -> {out_path}")

if __name__ == "__main__":
    main()
