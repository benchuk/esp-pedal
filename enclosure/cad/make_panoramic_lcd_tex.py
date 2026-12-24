#!/usr/bin/env python3
"""Generate crisp 1280x344 (2x 640x172) panoramic LCD UI texture for Rev 2.0 renders."""
from PIL import Image, ImageDraw, ImageFont
import math, os

W, H = 1280, 344
img = Image.new("RGB", (W, H), (10, 12, 16))
d = ImageDraw.Draw(img)

def font(size, bold=True):
    paths = [
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf" if bold else "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
    ]
    for p in paths:
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()

# Top header bar (compact retro-modern)
d.rectangle([0, 0, W, 46], fill=(22, 25, 32))
d.line([0, 46, W, 46], fill=(55, 62, 74), width=2)
d.rounded_rectangle([16, 8, 178, 38], radius=6, fill=(235, 78, 22))
d.text((30, 11), "CHAIN x4", fill=(255, 255, 255), font=font(22))
d.text((200, 10), "OPTICAL VIBE  //  68 PHOTOCELL", fill=(238, 240, 244), font=font(23))
d.text((920, 12), "48kHz  2.6ms  87%", fill=(110, 230, 150), font=font(20))

# Left section: Signal Chain badges
chain = [("OD", True, (240, 140, 30)), ("VIBE", True, (235, 78, 22)), ("ECHO", True, (50, 200, 235)), ("FLNG", False, (90, 96, 108))]
x0 = 24
for name, on, col in chain:
    bg = col if on else (32, 36, 44)
    fg = (12, 14, 18) if on else (120, 126, 138)
    d.rounded_rectangle([x0, 68, x0+104, 118], radius=8, fill=bg, outline=(255,255,255) if name=="VIBE" else col, width=3 if name=="VIBE" else 1)
    d.text((x0+18, 80), name, fill=fg, font=font(24))
    if name != "FLNG":
        d.line([x0+108, 93, x0+124, 93], fill=(160, 170, 185), width=3)
    x0 += 128

# Center-left: glowing photocell lamp + 4 orbiting phase bulbs
cx, cy = 260, 198
for r, col in [(66, (45, 24, 12)), (52, (95, 42, 14)), (36, (195, 85, 20)), (22, (255, 195, 75))]:
    d.ellipse([cx-r, cy-r, cx+r, cy+r], fill=col)
for k in range(4):
    ang = k * math.pi / 2 + 0.45
    bx, by = cx + int(84 * math.cos(ang)), cy + int(56 * math.sin(ang))
    d.ellipse([bx-15, by-15, bx+15, by+15], fill=(40, 215, 245) if k%2==0 else (255, 120, 40), outline=(240,245,255), width=2)

# Right section: 4-stage notch sweep waveform
wx0, wy0, ww, wh = 540, 64, 710, 188
d.rounded_rectangle([wx0, wy0, wx0+ww, wy0+wh], radius=10, fill=(14, 18, 24), outline=(48, 56, 68), width=2)
for gx in range(wx0+70, wx0+ww, 70):
    d.line([gx, wy0+6, gx, wy0+wh-6], fill=(26, 32, 42), width=1)
for gy in range(wy0+47, wy0+wh, 47):
    d.line([wx0+6, gy, wx0+ww-6, gy], fill=(26, 32, 42), width=1)
pts1, pts2 = [], []
for i in range(0, ww-24, 4):
    t = i / (ww - 24) * 4.0 * math.pi
    y1 = wy0 + wh//2 - int(58 * math.sin(t) * (0.7 + 0.3*math.cos(t*0.5)))
    y2 = wy0 + wh//2 - int(44 * math.sin(t + 1.1))
    pts1.append((wx0+12+i, y1))
    pts2.append((wx0+12+i, y2))
d.line(pts2, fill=(55, 205, 240), width=4)
d.line(pts1, fill=(245, 105, 30), width=5)
d.text((wx0+18, wy0+12), "CHORUS MODE  |  THROB 82%  |  4-STAGE LDR", fill=(185, 198, 214), font=font(18))

# Bottom programmable POT label bar (aligned directly over the 3 physical knobs!)
d.rectangle([0, 268, W, H], fill=(20, 23, 30))
d.line([0, 268, W, 268], fill=(60, 68, 82), width=2)
pots = [("SPEED", "4.8 Hz", 0.64, (235, 224, 200)), ("INTENSITY", "84%", 0.84, (240, 92, 28)), ("VOLUME", "+3 dB", 0.72, (120, 220, 245))]
for idx, (lbl, val, frac, col) in enumerate(pots):
    px = 40 + idx * 410
    d.text((px, 276), lbl, fill=(180, 188, 202), font=font(20))
    d.text((px+230, 276), val, fill=col, font=font(22))
    d.rounded_rectangle([px, 310, px+360, 328], radius=6, fill=(40, 46, 56))
    d.rounded_rectangle([px, 310, px+int(360*frac), 328], radius=6, fill=col)

out = "/workspace/esp-pedal/media/lcd_apps_src/flat_optical_vibe_rev2_640x172.png"
os.makedirs(os.path.dirname(out), exist_ok=True)
img.save(out)
print("Saved panoramic LCD texture:", out, img.size)
