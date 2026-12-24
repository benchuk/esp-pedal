#!/usr/bin/env python3
"""Plot esp-pedal simulator results -> media/dsp_sim_demo.png (300 DPI, English).

Reads the CSV traces written by ./sim_main in ./out/.
Usage:  ./sim_main && python3 plot_results.py
"""
import os
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Circle

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out")
MEDIA = os.path.abspath(os.path.join(HERE, "..", "..", "media"))
os.makedirs(MEDIA, exist_ok=True)

plt.rcParams.update({
    "font.size": 10, "axes.titlesize": 12, "axes.labelsize": 10.5,
    "legend.fontsize": 9, "figure.dpi": 100, "axes.grid": True,
    "grid.alpha": 0.25, "axes.spines.top": False, "axes.spines.right": False,
})
C_DRY = "#8a8f98"
C_WET = "#d9480f"
C_DLY = "#1c64b4"


def load(name):
    return np.genfromtxt(os.path.join(OUT, name), delimiter=",", names=True, dtype=None, encoding="utf-8")


def leds_rgb(name):
    d = load(name)
    rgb = np.zeros((len(d), 8, 3))
    for i in range(8):
        for j, c in enumerate("rgb"):
            rgb[:, i, j] = d[f"{c}{i}"]
    return d["t"], rgb / 255.0


def draw_strip(ax, rgb, xs, y, r):
    """Draw 8 LEDs at data coords xs[i], y. r in points."""
    for i in range(8):
        col = np.clip(rgb[i], 0, 1)
        ax.scatter([xs[i]], [y], s=(r * 2.9) ** 2, color=col, alpha=0.20, lw=0, zorder=2)
        ax.scatter([xs[i]], [y], s=(r * 2.0) ** 2, color=[col], edgecolors="#333333", lw=0.8, zorder=3)


od = load("overdrive.csv")
tc = load("overdrive_transfer.csv")
dl = load("delay.csv")
tn = np.genfromtxt(os.path.join(OUT, "tuner_status.csv"), delimiter=",",
                   names=["t", "p0", "p1", "p2", "note", "cents", "frequency_hz", "bpm", "text"],
                   dtype=None, encoding="utf-8")
t_tl, rgb_tl = leds_rgb("tuner_leds.csv")
t_ol, rgb_ol = leds_rgb("overdrive_leds.csv")
t_dl, rgb_dl = leds_rgb("delay_leds.csv")

fig = plt.figure(figsize=(16, 15))
outer = fig.add_gridspec(3, 1, hspace=0.42, left=0.055, right=0.975, top=0.905, bottom=0.045)
fig.suptitle("esp-pedal  -  DSP Effect SDK simulator demo (48 kHz, 64-sample blocks, float mono)",
             fontsize=17, fontweight="bold", y=0.975)
fig.text(0.5, 0.950, "Same C11 effect sources run on the ESP32-S3 firmware and in this desktop simulator   |   2bitornot2bit.com",
         ha="center", fontsize=10.5, color="#555555")

# ============================================================ row 1: overdrive
g1 = outer[0].subgridspec(1, 3, width_ratios=[2.5, 1.15, 1.0], wspace=0.25)
ax = fig.add_subplot(g1[0])
m = (od["t"] >= 0.0) & (od["t"] <= 1.5)
ax.plot(od["t"][m], od["dry"][m], color=C_DRY, lw=0.8, label="Dry guitar (E2 + A2 + E4 pluck)")
ax.plot(od["t"][m], od["wet"][m], color=C_WET, lw=0.8, alpha=0.9, label="Overdrive output (Drive 55 %, Tone 55 %)")
ax.set_xlim(0, 1.5)
ax.set_ylim(-1.05, 1.45)
ax.set_yticks([-1, -0.5, 0, 0.5, 1])
ax.set_xlabel("Time (s)")
ax.set_ylabel("Amplitude (full scale = 1.0)")
ax.set_title("1a.  Overdrive: dry vs. processed - clipping adds sustain", loc="left", fontweight="bold")
ax.legend(loc="upper left", framealpha=0.95, ncol=1, bbox_to_anchor=(0.0, 1.0))

axi = ax.inset_axes([0.60, 0.60, 0.385, 0.27])
mz = (od["t"] >= 0.10) & (od["t"] <= 0.15)
axi.plot(od["t"][mz] * 1000, od["dry"][mz], color=C_DRY, lw=1.0)
axi.plot(od["t"][mz] * 1000, od["wet"][mz], color=C_WET, lw=1.0)
axi.set_title("zoom 100-150 ms", fontsize=8.5, pad=2)
axi.tick_params(labelsize=7.5)
axi.set_xlabel("ms", fontsize=8, labelpad=0)
axi.grid(alpha=0.2)
axi.set_facecolor("#fbfbfb")

ax2 = fig.add_subplot(g1[1])
ax2.plot(tc["x"], tc["clean"], color=C_DRY, lw=1.4, ls="--", label="Clean (y = x)")
g25 = 1 + 49 * 0.25 ** 2
xs = tc["x"]
ax2.plot(xs, np.tanh(g25 * xs + 0.15) - np.tanh(0.15), color="#f08c00", lw=1.8, label="Drive 25 %")
ax2.plot(xs, tc["drive"], color=C_WET, lw=2.0, label="Drive 55 %")
ax2.plot(xs, tc["boost"], color="#862e9c", lw=2.0, label="+ Boost (FS_LEFT)")
ax2.set_xlabel("Input")
ax2.set_ylabel("Clipper output")
ax2.set_title("1b.  Soft-clipping transfer curve\n(asymmetric, tube-like)", loc="left", fontweight="bold")
ax2.legend(loc="lower right", fontsize=8.5)
ax2.set_xlim(-1, 1)
ax2.set_ylim(-1.15, 1.15)

# overdrive LED VU snapshots
axv = fig.add_subplot(g1[2])
axv.set_xlim(-0.7, 7.7)
axv.set_ylim(-0.6, 4.6)
axv.axis("off")
axv.set_title("1c.  LED VU meter snapshots\n(LED 8 = clip)", loc="left", fontweight="bold")
for row, (ts, lab) in enumerate([(0.07, "t = 0.07 s  attack"), (0.50, "t = 0.50 s  decay"),
                                 (1.30, "t = 1.30 s  tail"), (1.66, "t = 1.66 s  Boost ON")]):
    k = int(np.argmin(np.abs(t_ol - ts)))
    y = 3.7 - row * 1.15
    draw_strip(axv, rgb_ol[k], np.arange(8), y, 7.5)
    axv.text(-0.6, y + 0.5, lab, fontsize=9, va="center")
for i in range(8):
    axv.text(i, -0.45, str(i + 1), ha="center", fontsize=8, color="#444")

# ============================================================ row 2: delay
g2 = outer[1].subgridspec(1, 2, width_ratios=[2.6, 1.0], wspace=0.16)
ax = fig.add_subplot(g2[0])
m = (dl["t"] >= 0.0) & (dl["t"] <= 4.5)
ax.plot(dl["t"][m], dl["dry"][m] + 1.35, color=C_DRY, lw=0.7)
ax.plot(dl["t"][m], dl["wet"][m] - 1.35, color=C_DLY, lw=0.7)
ax.axhline(0, color="#cccccc", lw=0.8)
ax.text(0.02, 2.02, "DRY INPUT", color="#555", fontweight="bold", fontsize=9.5)
ax.text(0.02, -0.62, "DELAY OUTPUT", color=C_DLY, fontweight="bold", fontsize=9.5)
for tt, lab in [(1.0, "tap 1"), (1.5, "tap 2"), (2.0, "tap 3"), (2.5, "tap 4")]:
    ax.axvline(tt, color="#e67700", lw=1.2, ls="--", alpha=0.8)
    ax.text(tt, 2.42, lab, color="#e67700", fontsize=8.5, ha="center")
ax.axvspan(3.2, 4.1, color="#15aabf", alpha=0.10)
ax.text(3.65, 2.42, "FREEZE (FS_LEFT)", ha="center", color="#0b7285", fontsize=9, fontweight="bold")
for tt in (3.2, 4.1):
    ax.axvline(tt, color="#0b7285", lw=1.0, ls=":")

def arrow_span(x1, x2, y, text, color):
    ax.annotate("", xy=(x2, y), xytext=(x1, y), arrowprops=dict(arrowstyle="<->", color=color, lw=1.3))
    ax.text((x1 + x2) / 2, y - 0.10, text, ha="center", va="top", color=color, fontsize=9, fontweight="bold",
            bbox=dict(fc="white", ec="none", alpha=0.85, pad=1))

arrow_span(0.05, 0.25, -2.12, "200 ms (Time pot)", "#444444")
arrow_span(2.30, 2.80, -2.12, "500 ms = 120 BPM (tap tempo)", "#c92a2a")
arrow_span(3.31, 3.81, -2.12, "500 ms held", "#0b7285")
ax.set_xlim(0, 4.5)
ax.set_ylim(-2.75, 2.62)
ax.set_yticks([])
ax.spines["left"].set_visible(False)
ax.set_xlabel("Time (s)")
ax.set_title("2a.  Tape delay: echoes at 200 ms (Time pot), then at 500 ms after 4 taps on FS_RIGHT; Freeze holds the loop", loc="left", fontweight="bold")
ax.grid(axis="x", alpha=0.25)

axd = fig.add_subplot(g2[1])
img = np.transpose(rgb_dl, (1, 0, 2))
axd.imshow(img, aspect="auto", origin="lower", interpolation="nearest",
           extent=[t_dl[0], t_dl[-1], 0.5, 8.5])
for tt in [1.0, 1.5, 2.0, 2.5]:
    axd.axvline(tt, color="#ffd43b", lw=1.0, ls="--")
axd.set_xlabel("Time (s)")
axd.set_ylabel("LED index")
axd.set_yticks(range(1, 9))
axd.set_title("2b.  Delay LED strip over time\n(beat flashes; LED 8 cyan = freeze)", loc="left", fontweight="bold")
axd.grid(False)

# ============================================================ row 3: tuner
g3 = outer[2].subgridspec(1, 2, width_ratios=[2.6, 1.0], wspace=0.16)
ax = fig.add_subplot(g3[0])
tt = tn["t"]
f = tn["frequency_hz"].astype(float)
cents = tn["cents"].astype(float)
valid = f > 0
cc = np.where(valid, cents, np.nan)
ax.axhspan(-3, 3, color="#2f9e44", alpha=0.15, label="in tune (+/- 3 cents)")
ax.axhline(0, color="#2f9e44", lw=1)
ax.plot(tt, cc, color="#222222", lw=1.6, label="Detected pitch error (cents)")
segs = [(0.05, 1.00, 0.0, "A2   110.00 Hz"), (1.10, 1.90, 30.0, "A2   +30 cents"),
        (2.00, 2.80, -20.0, "A2   -20 cents"), (2.90, 3.70, 0.0, "E2   82.41 Hz"),
        (3.80, 4.60, 0.0, "E4   329.63 Hz")]
for a, b, ref, lab in segs:
    ax.hlines(ref, a, b, color="#c92a2a", lw=2.0, ls=(0, (4, 2)))
    ax.text((a + b) / 2, 56, lab, ha="center", fontsize=9.5, fontweight="bold", color="#333")
ax.plot([], [], color="#c92a2a", lw=2, ls=(0, (4, 2)), label="True pitch error")
ax.set_xlim(0, 5.0)
ax.set_ylim(-62, 62)
ax.set_xlabel("Time (s)")
ax.set_ylabel("Pitch error (cents)")
ax.set_title("3a.  Chromatic tuner (YIN): detected note and cents vs. time", loc="left", fontweight="bold")
ax.legend(loc="upper right", ncol=1, fontsize=8.5, bbox_to_anchor=(0.995, 0.80))

for a, b, ref, lab in segs:
    mm = (tt > a + 0.35) & (tt < b - 0.05) & valid
    if mm.any():
        note = tn["note"][mm][-1]
        fe = np.median(f[mm])
        ce = np.median(cents[mm])
        ax.text((a + b) / 2, -55, f"{note}    {fe:.2f} Hz    {ce:+.1f} c", ha="center", va="center", fontsize=9,
                bbox=dict(boxstyle="round,pad=0.25", fc="white", ec="#999999", alpha=0.95))

axt = fig.add_subplot(g3[1])
axt.set_xlim(-0.7, 7.7)
axt.set_ylim(-0.9, 4.7)
axt.axis("off")
axt.set_title("3b.  Tuner LED bar snapshots", loc="left", fontweight="bold")
snaps = [(0.60, "A2 in tune"), (1.60, "A2 +30 cents (sharp)"), (2.50, "A2 -20 cents (flat)"), (4.30, "E4 in tune")]
for row, (ts, lab) in enumerate(snaps):
    k = int(np.argmin(np.abs(t_tl - ts)))
    kk = int(np.argmin(np.abs(tt - ts)))
    y = 3.75 - row * 1.25
    draw_strip(axt, rgb_tl[k], np.arange(8), y, 7.5)
    axt.text(-0.6, y + 0.52, f"{lab}   ->   {tn['note'][kk]}  {tn['cents'][kk]:+.1f} c", fontsize=9, va="center")
for i in range(8):
    axt.text(i, -0.25, str(i + 1), ha="center", fontsize=8, color="#444")
axt.text(3.5, -0.8, "red = flat      green = in tune      blue = sharp", ha="center", fontsize=8.5, color="#444")

out = os.path.join(MEDIA, "dsp_sim_demo.png")
fig.savefig(out, dpi=300)
print("wrote", out)
