
import math, sys
sys.path.insert(0, "/workspace/esp-pedal/media/lcd_apps_src")
from ui import *

OUT = "/workspace/esp-pedal/media/lcd_apps_src/"

def reel(c, cx, cy, R, rot, accent):
    # outer rim
    c.ellipse((cx - R, cy - R, cx + R, cy + R), fill=(28, 31, 38), outline=(200, 204, 210), width=6)
    # tape wound on reel
    Rt = R * 0.80
    c.ellipse((cx - Rt, cy - Rt, cx + Rt, cy + Rt), fill=(92, 50, 24), outline=(150, 86, 40), width=3)
    for k in range(6):
        rr = Rt * (0.55 + 0.07 * k)
        c.ellipse((cx - rr, cy - rr, cx + rr, cy + rr), outline=(120, 66, 30), width=2)
    # spokes / flange holes
    hub = R * 0.36
    for k in range(3):
        a = math.radians(rot + k * 120)
        a2 = math.radians(rot + k * 120 + 60)
        # triangular cut-out windows between spokes
        p1 = (cx + hub * 1.15 * math.cos(a), cy + hub * 1.15 * math.sin(a))
        p2 = (cx + Rt * 0.92 * math.cos(a + 0.35), cy + Rt * 0.92 * math.sin(a + 0.35))
        p3 = (cx + Rt * 0.92 * math.cos(a2 - 0.35), cy + Rt * 0.92 * math.sin(a2 - 0.35))
        p4 = (cx + hub * 1.15 * math.cos(a2), cy + hub * 1.15 * math.sin(a2))
        c.poly([p1, p2, p3, p4], fill=(22, 24, 30))
    for k in range(3):
        a = math.radians(rot + k * 120 - 30)
        c.line([(cx + hub * 0.9 * math.cos(a), cy + hub * 0.9 * math.sin(a)),
                (cx + Rt * 0.98 * math.cos(a), cy + Rt * 0.98 * math.sin(a))], fill=(215, 218, 222), width=9)
    c.ellipse((cx - hub, cy - hub, cx + hub, cy + hub), fill=(210, 212, 216), outline=(120, 124, 130), width=3)
    c.ellipse((cx - hub * 0.35, cy - hub * 0.35, cx + hub * 0.35, cy + hub * 0.35), fill=(40, 42, 48))
    # rotation marker
    a = math.radians(rot)
    mx, my = cx + R * 0.9 * math.cos(a), cy + R * 0.9 * math.sin(a)
    c.ellipse((mx - 9, my - 9, mx + 9, my + 9), fill=accent, glow=True)

def tape_echo():
    c = C(); background(c)
    header(c, "TAPE ECHO", "EP-01  /  STEREO TAPE DELAY")
    panel(c, (28, 112, 800, 610))
    # tape path
    L = (230, 350); Rr = (600, 350); R = 170
    c.line([(L[0], L[1] - R * 0.82), (Rr[0], Rr[1] - R * 0.82)], fill=(170, 110, 60), width=10)
    c.line([(L[0], L[1] + R * 0.82), (Rr[0], Rr[1] + R * 0.82)], fill=(170, 110, 60), width=10)
    reel(c, *L, R, 20, ORANGE)
    reel(c, *Rr, R, 55, ORANGE)
    # heads
    for i, (hx, lab) in enumerate([(352, "REC"), (415, "PB 1"), (478, "PB 2")]):
        c.rrect((hx - 22, 520, hx + 22, 566), 6, fill=(60, 64, 72), outline=(190, 194, 200), width=3)
        c.text((hx, 588), lab, font("mono", 22), GREY, anchor="mm")
    c.text((230, 150), "SUPPLY", font("mono", 28), GREY, anchor="mm")
    c.text((600, 150), "TAKE-UP", font("mono", 28), GREY, anchor="mm")
    # tape speed / mode pills
    c.rrect((60, 140, 150, 140), 1)
    # right side: BPM + decay timeline
    panel(c, (824, 112, 1252, 400))
    c.text((1038, 150), "TAP TEMPO", font("mono", 32), GREY, anchor="mm")
    c.text((1038, 262), "120 BPM", font("bold", 118), ORANGE, anchor="mm", glow=True)
    # beat dots
    for i in range(4):
        x = 1038 - 75 + i * 50
        c.ellipse((x - 13, 340, x + 13, 366), fill=ORANGE if i == 0 else (60, 50, 44), glow=(i == 0))
    c.text((1038, 384), "1/4 NOTE = 500 ms", font("mono", 28), GREY, anchor="mm")

    panel(c, (824, 420, 1252, 818))
    c.text((848, 450), "ECHO DECAY", font("mono", 30), GREY, anchor="lm")
    c.text((1228, 450), "FDBK 45%", font("mono", 30), ORANGE, anchor="rm")
    base = 780
    n = 8
    for i in range(n):
        h = 280 * (0.45 ** (i * 0.75)) * 1.0 + 10
        x = 856 + i * 49
        col = ORANGE if i == 0 else (255, int(102 + 60 * i / n), int(26 + 120 * i / n))
        if i > 0:
            f = i / (n - 1)
            col = (int(255 - 200 * f), int(120 + 70 * f), int(40 + 200 * f))
        c.rrect((x, base - h, x + 32, base), 5, fill=col, glow=(i < 3))
    c.line([(844, base), (1234, base)], fill=LINE, width=3)

    # left bottom: tape params strip
    panel(c, (28, 630, 800, 818))
    params = [("WOW", 0.25), ("FLUTTER", 0.18), ("SATURATION", 0.62), ("TONE", 0.48)]
    for i, (lab, v) in enumerate(params):
        x = 60 + i * 186
        c.text((x, 670), lab, font("mono", 26), GREY, anchor="lm")
        c.rrect((x, 700, x + 160, 722), 8, fill=(34, 38, 46))
        c.rrect((x, 700, x + 160 * v, 722), 8, fill=CYAN if i < 2 else ORANGE)
        c.text((x, 760), f"{int(v*100)}%", font("bold", 36), WHITE, anchor="lm")
    bottom_bar(c, [("TIME", "500ms"), ("FDBK", "45%"), ("MIX", "40%")])
    return c.finish()

def optical_vibe():
    c = C(); background(c)
    header(c, "OPTICAL VIBE", "EP-03  /  PHOTOCELL MODULATION", accent=CYAN)
    # rotary phase dial
    panel(c, (28, 112, 640, 818))
    cx, cy, R = 334, 440, 240
    # outer tick ring
    for k in range(60):
        a = math.radians(k * 6)
        r0 = R + 14; r1 = R + (34 if k % 5 == 0 else 24)
        col = (90, 96, 108) if k % 5 else (170, 176, 186)
        c.line([(cx + r0 * math.cos(a), cy + r0 * math.sin(a)), (cx + r1 * math.cos(a), cy + r1 * math.sin(a))], fill=col, width=3)
    cols = [CYAN, (60, 150, 255), VIOLET, MAGENTA, (255, 90, 120), ORANGE]
    # swirl arms
    for arm in range(6):
        pts = []
        for t in range(0, 101):
            u = t / 100
            a = math.radians(arm * 60 + 35 + u * 150)
            r = 30 + u * (R - 40)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
        c.line(pts, fill=cols[arm], width=12, glow=True)
    for rr, col in [(R, (80, 86, 98)), (R * 0.66, (50, 56, 66)), (R * 0.33, (50, 56, 66))]:
        c.ellipse((cx - rr, cy - rr, cx + rr, cy + rr), outline=col, width=3)
    # phase pointer
    a = math.radians(-60)
    px, py = cx + (R + 4) * math.cos(a), cy + (R + 4) * math.sin(a)
    c.ellipse((px - 18, py - 18, px + 18, py + 18), fill=WHITE, glow=True)
    c.ellipse((cx - 34, cy - 34, cx + 34, cy + 34), fill=(12, 14, 18), outline=WHITE, width=4)
    c.text((cx, cy), "", font("bold", 10), WHITE)
    c.text((cx, 782), "PHASE  SWIRL", font("mono", 30), GREY, anchor="mm")

    # LFO
    panel(c, (664, 112, 1252, 500))
    c.text((690, 146), "LFO  /  LIVE", font("mono", 30), GREY, anchor="lm")
    c.text((1226, 146), "4.2 Hz", font("mono", 32), CYAN, anchor="rm")
    x0, x1, ym, amp = 690, 1226, 330, 110
    for gx in range(x0, x1 + 1, 67):
        c.line([(gx, 180), (gx, 475)], fill=(30, 34, 42), width=2)
    for gy in (ym - amp, ym, ym + amp):
        c.line([(x0, gy), (x1, gy)], fill=(30, 34, 42), width=2)
    pts = []
    for i in range(400):
        u = i / 399
        x = x0 + u * (x1 - x0)
        y = ym - amp * math.sin(u * math.pi * 2 * 2.5)
        pts.append((x, y))
    c.line(pts, fill=CYAN, width=7, glow=True)
    # moving dot
    u = 0.31
    dx = x0 + u * (x1 - x0); dy = ym - amp * math.sin(u * math.pi * 2 * 2.5)
    c.ellipse((dx - 14, dy - 14, dx + 14, dy + 14), fill=WHITE, glow=True)

    # mode toggle
    panel(c, (664, 520, 1252, 818))
    c.rrect((690, 586, 1226, 676), 45, fill=(28, 32, 40), outline=LINE, width=3)
    c.rrect((694, 590, 958, 672), 41, fill=ORANGE, glow=True)
    c.text((826, 631), "CHORUS", font("bold", 44), (12, 12, 12), anchor="mm")
    c.text((1092, 631), "VIBRATO", font("bold", 44), GREY, anchor="mm")
    # photocell lamps
    c.text((690, 724), "PHOTOCELLS", font("mono", 28), GREY, anchor="lm")
    for i in range(4):
        x = 690 + i * 70
        lvl = [1.0, 0.55, 0.2, 0.75][i]
        col = tuple(int(v * (0.25 + 0.75 * lvl)) for v in ORANGE)
        c.ellipse((x, 752, x + 40, 792), fill=col, outline=(120, 90, 60), width=3, glow=(lvl > 0.5))
    c.rrect((1000, 790, 1226, 790), 1)
    bottom_bar(c, [("SPEED", "4.2Hz"), ("INTENSITY", "78%"), ("MIX", "65%")])
    return c.finish()

def octave_fuzz():
    c = C(); background(c)
    header(c, "OCTAVE FUZZ", "EP-04  /  OCTAVIA-STYLE FUZZ", accent=ORANGE)
    # oscilloscope
    panel(c, (28, 112, 790, 640))
    c.text((54, 146), "OUTPUT  SCOPE", font("mono", 30), GREY, anchor="lm")
    c.text((764, 146), "CLIPPED", font("mono", 30), ORANGE, anchor="rm")
    gx0, gx1, gy0, gy1 = 54, 764, 176, 614
    c.rect((gx0, gy0, gx1, gy1), fill=(6, 14, 10))
    for i in range(11):
        x = gx0 + i * (gx1 - gx0) / 10
        c.line([(x, gy0), (x, gy1)], fill=(20, 50, 34), width=2)
    for i in range(7):
        y = gy0 + i * (gy1 - gy0) / 6
        c.line([(gx0, y), (gx1, y)], fill=(20, 50, 34), width=2)
    ym = (gy0 + gy1) / 2
    clip = 120
    # input ghost (thin sine)
    pts = []
    for i in range(600):
        u = i / 599
        pts.append((gx0 + u * (gx1 - gx0), ym - 195 * math.sin(u * math.pi * 2 * 3)))
    c.line(pts, fill=(70, 80, 76), width=3)
    # clipped octave waveform: rectified-ish + hard clip
    pts = []
    for i in range(900):
        u = i / 899
        s = math.sin(u * math.pi * 2 * 3)
        v = abs(s) * 1.6 - 0.55 + 0.25 * s  # octave-ish
        v = max(-1, min(1, v * 1.8))
        pts.append((gx0 + u * (gx1 - gx0), ym - clip * 1.45 * v))
    c.line(pts, fill=GREEN, width=7, glow=True)
    # clip threshold lines
    for yy in (ym - clip * 1.45, ym + clip * 1.45):
        for xx in range(gx0, gx1, 24):
            c.line([(xx, yy), (xx + 12, yy)], fill=ORANGE, width=3)

    # tube + clipping curve
    panel(c, (814, 112, 1252, 640))
    c.text((838, 146), "DIODE CLIP", font("mono", 30), GREY, anchor="lm")
    # vacuum tube
    tx, tb, tt = 930, 560, 250
    c.rrect((tx - 62, tt, tx + 62, tb), 60, fill=(26, 30, 36), outline=(170, 176, 186), width=4)
    # glow inside
    c.ellipse((tx - 34, 380, tx + 34, 520), fill=(255, 120, 30), glow=True)
    c.ellipse((tx - 18, 410, tx + 18, 500), fill=(255, 210, 120), glow=True)
    # plates
    c.rect((tx - 40, 330, tx - 32, 530), fill=(120, 126, 136))
    c.rect((tx + 32, 330, tx + 40, 530), fill=(120, 126, 136))
    c.rect((tx - 70, tb, tx + 70, tb + 26), fill=(70, 74, 82))
    for i in range(4):
        x = tx - 45 + i * 30
        c.rect((x - 4, tb + 26, x + 4, tb + 46), fill=(170, 176, 186))
    # transfer curve
    px0, px1, py0, py1 = 1040, 1226, 200, 560
    c.rect((px0, py0, px1, py1), fill=(6, 10, 12), outline=LINE, width=2)
    mx, my = (px0 + px1) / 2, (py0 + py1) / 2
    c.line([(px0, my), (px1, my)], fill=(40, 46, 56), width=2)
    c.line([(mx, py0), (mx, py1)], fill=(40, 46, 56), width=2)
    pts = []
    for i in range(200):
        u = -1 + 2 * i / 199
        v = math.tanh(3.2 * u) if u > 0 else math.tanh(2.2 * u) * 0.8
        pts.append((mx + u * (px1 - px0) / 2 * 0.92, my - v * (py1 - py0) / 2 * 0.85))
    c.line(pts, fill=ORANGE, width=6, glow=True)

    # octave badge + meters
    panel(c, (28, 660, 1252, 818))
    c.rrect((54, 690, 440, 788), 16, fill=ORANGE, glow=True)
    c.text((247, 739), "OCTAVE UP: ON", font("bold", 50), (14, 12, 10), anchor="mm")
    for i, (lab, v, col) in enumerate([("INPUT", 0.62, GREEN), ("FUZZ", 0.85, ORANGE), ("OUTPUT", 0.70, CYAN)]):
        x = 490 + i * 255
        c.text((x, 704), lab, font("mono", 28), GREY, anchor="lm")
        c.rrect((x, 734, x + 220, 760), 8, fill=(34, 38, 46))
        c.rrect((x, 734, x + 220 * v, 760), 8, fill=col)
        c.text((x + 220, 704), f"{int(v*100)}%", font("mono", 28), WHITE, anchor="rm")
    bottom_bar(c, [("FUZZ", "85%"), ("TONE", "60%"), ("LEVEL", "70%")])
    return c.finish()

def icon(c, kind, cx, cy, col, s=1.0):
    if kind == "echo":
        for i, r in enumerate((22, 44, 66)):
            c.arc((cx - r * s, cy - r * s, cx + r * s, cy + r * s), -60, 60, fill=col, width=int(8 * s))
        c.ellipse((cx - 12 * s, cy - 12 * s, cx + 12 * s, cy + 12 * s), fill=col)
    elif kind == "flanger":
        for ph, cc in ((0, col), (math.pi * 0.6, tuple(int(v * 0.5) for v in col))):
            pts = []
            for i in range(120):
                u = i / 119
                pts.append((cx - 80 * s + u * 160 * s, cy + 40 * s * math.sin(u * math.pi * 4 + ph)))
            c.line(pts, fill=cc, width=int(7 * s))
    elif kind == "vibe":
        for arm in range(4):
            pts = []
            for t in range(60):
                u = t / 59
                a = arm * math.pi / 2 + u * 2.6
                r = 8 * s + u * 62 * s
                pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
            c.line(pts, fill=col, width=int(7 * s))
    elif kind == "oct":
        pts = [(cx - 80 * s, cy + 40 * s)]
        xs = [-80, -60, -60, -20, -20, 20, 20, 60, 60, 80]
        ys = [40, 40, -40, -40, 40, 40, -40, -40, 40, 40]
        c.line([(cx + x * s, cy + y * s) for x, y in zip(xs, ys)], fill=col, width=int(7 * s))
        c.text((cx + 62 * s, cy - 58 * s), "+8", font("bold", int(26 * s)), col, anchor="mm")
    elif kind == "fuzz":
        pts = []
        for i in range(200):
            u = i / 199
            v = max(-0.6, min(0.6, 1.8 * math.sin(u * math.pi * 4)))
            pts.append((cx - 80 * s + u * 160 * s, cy - v * 70 * s))
        c.line(pts, fill=col, width=int(7 * s))
    elif kind == "od":
        pts = []
        for i in range(200):
            u = -1 + 2 * i / 199
            pts.append((cx + u * 75 * s, cy - math.tanh(2.0 * u) * 55 * s))
        c.line(pts, fill=col, width=int(7 * s))
    elif kind == "tuner":
        c.arc((cx - 50 * s, cy - 50 * s, cx + 50 * s, cy + 50 * s), 200, 340, fill=col, width=int(7 * s))
        c.line([(cx, cy + 20 * s), (cx, cy - 40 * s)], fill=col, width=int(7 * s))

def launcher():
    c = C(); background(c)
    header(c, "ESP-PEDAL OS", "APP LAUNCHER", accent=ORANGE)
    apps = [("ECHO", "echo", "EP-01"), ("FLANGER", "flanger", "EP-02"), ("OPTICAL VIBE", "vibe", "EP-03"),
            ("OCT FUZZ", "oct", "EP-04"), ("FUZZ", "fuzz", "EP-05"), ("OVERDRIVE", "od", "EP-06")]
    x0, y0, tw, th, gap = 28, 112, 394, 290, 21
    for i, (name, kind, code) in enumerate(apps):
        col_i, row = i % 3, i // 3
        x = x0 + col_i * (tw + gap)
        y = y0 + row * (th + gap)
        sel = name == "OPTICAL VIBE"
        if sel:
            c.rrect((x - 6, y - 6, x + tw + 6, y + th + 6), 22, fill=ORANGE, glow=True)
            c.rrect((x, y, x + tw, y + th), 18, fill=(40, 24, 14))
        else:
            c.rrect((x, y, x + tw, y + th), 18, fill=PANEL, outline=LINE, width=3)
        ic = (20, 14, 10) if sel else CYAN
        if sel:
            c.rrect((x, y, x + tw, y + th), 18, fill=ORANGE)
            ic = (24, 16, 10)
        icon(c, kind, x + tw / 2, y + 118, ic, 1.15)
        c.text((x + tw / 2, y + 240), name, font("bold", 48), (20, 14, 10) if sel else WHITE, anchor="mm")
    # tuner bar
    y = 734
    c.rrect((28, y, 1252, y + 84), 16, fill=PANEL, outline=LINE, width=3)
    icon(c, "tuner", 90, y + 44, GREEN, 0.55)
    c.text((140, y + 42), "TUNER", font("bold", 44), WHITE, anchor="lm")
    c.text((1230, y + 42), "REF 440 Hz", font("mono", 30), GREY, anchor="rm")
    # footer hint
    c.text((28, 880), "A / TAP: PREV", font("mono", 32), GREY, anchor="lm")
    c.text((640, 880), "BYPASS: LOAD APP", font("mono", 32), ORANGE, anchor="mm")
    c.text((1252, 880), "B / HOLD: NEXT", font("mono", 32), GREY, anchor="rm")
    return c.finish()

def tuner():
    c = C(); background(c)
    header(c, "CHROMATIC TUNER", "EP-00  /  GUITAR", accent=GREEN)
    cx, cy, R = 640, 640, 470
    # arc band from 200deg to 340deg (upper arc)
    a_start, a_end = 205, 335
    def pt(a, r):
        return (cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a)))
    # colored zones
    segs = [(205, 262, (200, 40, 50)), (262, 278, (230, 170, 40)), (278, 282, GREEN), (282, 298, (230, 170, 40)), (298, 335, (40, 110, 230))]
    for a0, a1, col in segs:
        c.arc((cx - R, cy - R, cx + R, cy + R), a0, a1, fill=tuple(int(v * 0.55) for v in col), width=44)
    # ticks
    for k in range(51):
        cents = -50 + k * 2
        a = 270 + cents * (65 / 50)
        r0 = R - 34
        r1 = R - (78 if k % 5 == 0 else 58)
        col = (170, 176, 186) if k % 5 == 0 else (90, 96, 108)
        if k == 25: col = GREEN
        c.line([pt(a, r0), pt(a, r1)], fill=col, width=5 if k % 5 else 7)
    # strobe segments along inner arc, aligned at center
    rs = R - 110
    for k in range(41):
        cents = -50 + k * 2.5
        a = 270 + cents * (65 / 50)
        col = GREEN if abs(cents) <= 2.5 else (50, 90, 66)
        c.line([pt(a, rs - 26), pt(a, rs + 26)], fill=col, width=10, glow=(abs(cents) <= 2.5))
    # needle at 0
    c.line([pt(270, R - 150), pt(270, R + 30)], fill=GREEN, width=12, glow=True)
    nx, ny = pt(270, R + 30)
    c.poly([(nx - 22, ny - 30), (nx + 22, ny - 30), (nx, ny + 4)], fill=GREEN)
    # labels
    lx, ly = pt(205, R + 4)
    c.text((lx - 10, ly + 60), "-50¢", font("bold", 40), (255, 80, 90), anchor="mm")
    c.text((lx - 10, ly + 104), "FLAT", font("mono", 30), (200, 70, 80), anchor="mm")
    rx, ry = pt(335, R + 4)
    c.text((rx + 10, ry + 60), "+50¢", font("bold", 40), (80, 150, 255), anchor="mm")
    c.text((rx + 10, ry + 104), "SHARP", font("mono", 30), (70, 130, 230), anchor="mm")
    c.text((cx, cy - R - 44), "0¢", font("bold", 40), GREEN, anchor="mm")
    # note
    c.text((cx - 10, 560), "A", font("bold", 330), WHITE, anchor="mm", glow=True)
    c.text((cx + 118, 650), "2", font("bold", 110), ORANGE, anchor="mm")
    c.text((cx - 120, 762), "110.0 Hz", font("mono", 50), GREY, anchor="mm")
    c.text((cx + 130, 762), "+0.0¢", font("bold", 56), GREEN, anchor="mm", glow=True)
    c.rrect((cx - 120, 792, cx + 120, 792), 1)
    # in tune pill
    c.rrect((cx - 150, 250, cx + 150, 250), 1)
    bottom_bar(c, [("MUTE", "ON"), ("REF", "440 Hz"), ("BRIGHT", "80%")])
    # in-tune indicator
    return c.finish()

if __name__ == "__main__":
    for name, fn in [("tape_echo", tape_echo), ("optical_vibe", optical_vibe), ("octave_fuzz", octave_fuzz), ("launcher", launcher), ("tuner", tuner)]:
        fn().save(OUT + f"flat_{name}.png")
        print("saved", name)
