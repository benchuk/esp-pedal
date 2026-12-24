
import math
from PIL import Image, ImageDraw, ImageFont, ImageFilter

W, H = 1280, 960
S = 2  # supersample
ORANGE = (255, 102, 26)
CYAN = (0, 205, 255)
GREEN = (40, 230, 110)
MAGENTA = (255, 60, 190)
VIOLET = (150, 90, 255)
WHITE = (240, 240, 240)
GREY = (140, 146, 156)
DIM = (70, 76, 86)
BG = (8, 10, 13)
PANEL = (17, 20, 26)
LINE = (42, 48, 58)
KNOB_COLORS = [(232, 226, 210), ORANGE, (150, 156, 166)]

F = "/usr/share/fonts/truetype/sand-box/google/"
def font(kind, size):
    size = int(size * S)
    if kind == "bold":
        return ImageFont.truetype(F + "Chakra Petch/ChakraPetch-Bold.ttf", size)
    if kind == "semi":
        return ImageFont.truetype(F + "Chakra Petch/ChakraPetch-SemiBold.ttf", size)
    if kind == "med":
        return ImageFont.truetype(F + "Chakra Petch/ChakraPetch-Medium.ttf", size)
    if kind == "mono":
        return ImageFont.truetype(F + "IBM Plex Mono/IBMPlexMono-Bold.ttf", size)
    if kind == "monor":
        return ImageFont.truetype(F + "IBM Plex Mono/IBMPlexMono-Medium.ttf", size)
    return ImageFont.truetype(F + "Chakra Petch/ChakraPetch-Regular.ttf", size)

class C:
    def __init__(self):
        self.im = Image.new("RGB", (W * S, H * S), BG)
        self.glow = Image.new("RGB", (W * S, H * S), (0, 0, 0))
        self.d = ImageDraw.Draw(self.im)
        self.g = ImageDraw.Draw(self.glow)
    def s(self, v): return v * S
    def rect(self, box, **kw):
        self.d.rectangle([self.s(v) for v in box], **kw)
    def rrect(self, box, r, glow=False, **kw):
        b = [self.s(v) for v in box]
        self.d.rounded_rectangle(b, radius=self.s(r), **kw)
        if glow:
            col = kw.get("fill") or kw.get("outline")
            self.g.rounded_rectangle(b, radius=self.s(r), fill=col)
    def ellipse(self, box, glow=False, **kw):
        b = [self.s(v) for v in box]
        self.d.ellipse(b, **kw)
        if glow:
            col = kw.get("fill") or kw.get("outline")
            self.g.ellipse(b, fill=col if "fill" in kw else None, outline=col if "outline" in kw else None, width=kw.get("width", 1))
    def line(self, pts, fill, width=1, glow=False):
        p = [(self.s(x), self.s(y)) for x, y in pts]
        self.d.line(p, fill=fill, width=int(width * S), joint="curve")
        if glow:
            self.g.line(p, fill=fill, width=int(width * S * 1.6), joint="curve")
    def poly(self, pts, **kw):
        self.d.polygon([(self.s(x), self.s(y)) for x, y in pts], **kw)
    def arc(self, box, a0, a1, fill, width=1, glow=False):
        b = [self.s(v) for v in box]
        self.d.arc(b, a0, a1, fill=fill, width=int(width * S))
        if glow:
            self.g.arc(b, a0, a1, fill=fill, width=int(width * S * 1.5))
    def text(self, xy, t, f, fill, anchor="la", glow=False):
        self.d.text((self.s(xy[0]), self.s(xy[1])), t, font=f, fill=fill, anchor=anchor)
        if glow:
            self.g.text((self.s(xy[0]), self.s(xy[1])), t, font=f, fill=fill, anchor=anchor)
    def textw(self, t, f):
        return self.d.textlength(t, font=f) / S
    def finish(self):
        gl = self.glow.filter(ImageFilter.GaussianBlur(10 * S))
        import numpy as np
        a = np.asarray(self.im).astype(int) + (np.asarray(gl).astype(int) * 0.9).astype(int)
        out = Image.fromarray(np.clip(a, 0, 255).astype("uint8"))
        return out.resize((W, H), Image.LANCZOS)

def background(c):
    # subtle dot grid
    for x in range(20, W, 32):
        for y in range(20, H, 32):
            c.ellipse((x - 1.2, y - 1.2, x + 1.2, y + 1.2), fill=(26, 30, 38))

def status_icons(c, x_right=1250, y=44):
    # battery
    bx = x_right - 52
    c.rrect((bx, y - 13, bx + 44, y + 13), 4, outline=GREY, width=3)
    c.rect((bx + 45, y - 6, bx + 50, y + 6), fill=GREY)
    c.rect((bx + 5, y - 8, bx + 33, y + 8), fill=GREEN)
    # wifi
    wx = bx - 40
    for i, r in enumerate((26, 17, 8)):
        c.arc((wx - r, y + 12 - r, wx + r, y + 12 + r), 215, 325, fill=WHITE, width=4)
    c.ellipse((wx - 3.5, y + 8, wx + 3.5, y + 15), fill=WHITE)

def header(c, title, sub, accent=ORANGE):
    c.rect((0, 0, W, 88), fill=(13, 15, 20))
    c.rect((0, 86, W, 90), fill=accent)
    c.rect((28, 24, 40, 64), fill=accent)
    c.text((56, 44), title, font("bold", 56), WHITE, anchor="lm")
    tw = c.textw(title, font("bold", 48))
    pass
    status_icons(c)

def bottom_bar(c, items, accent=ORANGE):
    y0 = 842
    c.rect((0, y0, W, H), fill=(13, 15, 20))
    c.rect((0, y0, W, y0 + 4), fill=LINE)
    n = len(items)
    w = W / n
    for i, (lab, val) in enumerate(items):
        cx = w * i + w / 2
        if i:
            c.rect((w * i - 1, y0 + 24, w * i + 1, H - 24), fill=LINE)
        col = KNOB_COLORS[i % 3]
        # knob glyph
        kx = w * i + 62
        ky = y0 + (H - y0) / 2
        c.ellipse((kx - 26, ky - 26, kx + 26, ky + 26), outline=col, width=5)
        ang = math.radians(-130 + 260 * [0.55, 0.45, 0.4][i % 3] + 30 * i)
        c.line([(kx, ky), (kx + 20 * math.sin(ang), ky - 20 * math.cos(ang))], fill=col, width=5)
        c.text((kx + 44, ky - 22), lab, font("mono", 28), GREY, anchor="lm")
        c.text((kx + 44, ky + 20), val, font("bold", 46), WHITE, anchor="lm")

def panel(c, box, r=14):
    c.rrect(box, r, fill=PANEL, outline=LINE, width=3)
