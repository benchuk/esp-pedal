
import sys, math
sys.path.insert(0, "/workspace/esp-pedal/media/lcd_apps_src")
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy import ndimage
import screens

MEDIA = "/workspace/esp-pedal/media/"
UP = 2
_hero0 = Image.open(MEDIA + "esp_pedal_hero_render.png").convert("RGB")
hero = _hero0.resize((_hero0.size[0] * UP, _hero0.size[1] * UP), Image.LANCZOS)
HW, HH = hero.size

# inner LCD quad: TL, TR, BR, BL
QUAD = [(x * UP, y * UP) for x, y in [(361.7, 172.4), (911.4, 119.2), (932.6, 262.5), (387.5, 326.1)]]

LEDS = [(x * UP, y * UP) for x, y in [(411.1, 366.7), (448.5, 362.2), (484.0, 358.2), (519.9, 353.9), (555.4, 349.3),
        (590.9, 345.0), (626.8, 340.9), (661.9, 336.5), (696.5, 332.4), (731.6, 328.0),
        (766.2, 323.6), (800.8, 319.8), (835.8, 315.5), (869.5, 311.6), (903.1, 307.5), (936.2, 305.2)]]

def find_coeffs(dst, src):
    # coefficients mapping output (dst) coords -> input (src) coords
    A = []
    B = []
    for (x, y), (u, v) in zip(dst, src):
        A.append([x, y, 1, 0, 0, 0, -u * x, -u * y])
        A.append([0, 0, 0, x, y, 1, -v * x, -v * y])
        B += [u, v]
    return np.linalg.solve(np.array(A, float), np.array(B, float))

def rounded_mask(w, h, r, ss=4):
    m = Image.new("L", (w * ss, h * ss), 0)
    ImageDraw.Draw(m).rounded_rectangle((0, 0, w * ss - 1, h * ss - 1), radius=r * ss, fill=255)
    return m.resize((w, h), Image.LANCZOS)

def place_screen(base, ui):
    w, h = ui.size
    src = [(0, 0), (w, 0), (w, h), (0, h)]
    coeffs = find_coeffs(QUAD, src)
    warped = ui.transform((HW, HH), Image.PERSPECTIVE, coeffs, Image.BICUBIC)
    mask_ui = rounded_mask(w, h, 26)
    mask = mask_ui.transform((HW, HH), Image.PERSPECTIVE, coeffs, Image.BICUBIC)
    # glossy reflection: take bright streaks from original screen and add subtly
    orig = np.asarray(base).astype(float)
    wp = np.asarray(warped).astype(float)
    lum = orig.mean(axis=2)
    # reflection streaks are slightly brighter neutral pixels of the glass
    refl = np.clip((lum - 14) / 60.0, 0, 1) * 0.35
    sat = orig.max(axis=2) - orig.min(axis=2)
    refl = refl * (sat < 40)  # only neutral glass reflections, not old graphics
    out = wp + refl[..., None] * 255 * 0.25
    out = np.clip(out, 0, 255)
    m = np.asarray(mask).astype(float)[..., None] / 255.0
    res = orig * (1 - m) + out * m
    return Image.fromarray(res.astype(np.uint8))

def lerp(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))

def led_colors(kind):
    n = len(LEDS)
    cols = []
    for i in range(n):
        t = i / (n - 1)
        if kind == "tape":
            cols.append(((255, 140, 20), 1.0))
        elif kind == "vibe":
            stops = [(0, 220, 255), (40, 120, 255), (150, 80, 255), (220, 50, 230)]
            k = t * (len(stops) - 1)
            j = min(int(k), len(stops) - 2)
            cols.append((lerp(stops[j], stops[j + 1], k - j), 1.0))
        elif kind == "fuzz":
            lvl = 0.72  # VU level
            if t > lvl:
                cols.append(((60, 70, 60), 0.12))
            elif t < 0.5:
                cols.append(((30, 230, 80), 1.0))
            elif t < 0.66:
                cols.append(((230, 220, 40), 1.0))
            else:
                cols.append(((255, 50, 30), 1.0))
        elif kind == "launcher":
            cols.append(((255, 120, 30) if i % 4 == 2 else (200, 210, 220), 0.9 if i % 4 == 2 else 0.55))
        elif kind == "tuner":
            if i in (7, 8):
                cols.append(((30, 255, 90), 1.0))
            else:
                cols.append(((30, 120, 60), 0.10))
    return cols

def recolor_leds(img, kind):
    a = np.asarray(img).astype(float)
    mx = a.max(axis=2); mn = a.min(axis=2)
    sat = mx - mn
    yy, xx = np.mgrid[0:HH, 0:HW]
    cols = led_colors(kind)
    out = a.copy()
    for (cx, cy), (col, inten) in zip(LEDS, cols):
        d = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2)
        region = d < 24 * UP
        # weight: colored light = saturation (glow) ; core brightness
        w = np.clip(sat / 70.0, 0, 1) * region
        core = (d < 6.5 * UP) & (mx > 170)
        lum = mx / 255.0
        colv = np.array(col, float)
        # new color proportional to original luminance, boosted by intensity
        target = colv[None, None, :] * (lum[..., None] ** 0.9) * (0.35 + 0.65 * inten)
        if inten < 0.2:
            target = target * 0.8 + np.array([18, 20, 22])[None, None, :] * lum[..., None]
        ww = np.clip(w + core * 1.0, 0, 1)[..., None]
        out = out * (1 - ww) + target * ww
    return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8))

JOBS = [
    ("lcd_app_tape_echo.png", screens.tape_echo, "tape"),
    ("lcd_app_optical_vibe.png", screens.optical_vibe, "vibe"),
    ("lcd_app_octave_fuzz.png", screens.octave_fuzz, "fuzz"),
    ("lcd_app_launcher.png", screens.launcher, "launcher"),
    ("lcd_app_tuner.png", screens.tuner, "tuner"),
]
for fn, gen, kind in JOBS:
    ui = gen()
    img = place_screen(hero, ui)
    img = recolor_leds(img, kind)
    img.save(MEDIA + fn)
    print("wrote", fn)
