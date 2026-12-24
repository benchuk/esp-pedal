#!/usr/bin/env python3
"""6-effect comparison figure for the esp-pedal simulator (English labels)."""
import ctypes, os, sys, wave
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
LIB = os.path.join(ROOT, "libesp_pedal.dylib" if sys.platform == "darwin" else "libesp_pedal.so")
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "sim_6_effects_overview.png")
FS = 48000

lib = ctypes.CDLL(LIB)
vp = ctypes.c_void_p
lib.ep_sim_create.restype = vp
lib.ep_sim_load_wav.argtypes = [vp, ctypes.c_char_p, ctypes.c_int]
lib.ep_sim_set_effect.argtypes = [vp, ctypes.c_int]
lib.ep_sim_set_bypass.argtypes = [vp, ctypes.c_int]
lib.ep_sim_set_loop.argtypes = [vp, ctypes.c_int]
lib.ep_sim_set_playing.argtypes = [vp, ctypes.c_int]
lib.ep_sim_process_block.argtypes = [vp, ctypes.POINTER(ctypes.c_float), ctypes.c_int]
lib.ep_sim_render.argtypes = [vp, ctypes.POINTER(ctypes.c_float), ctypes.c_int]
lib.ep_sim_render.restype = ctypes.c_int
lib.ep_sim_get_state.argtypes = [vp, ctypes.POINTER(ctypes.c_float)]
lib.ep_sim_effect_name.argtypes = [ctypes.c_int]
lib.ep_sim_effect_name.restype = ctypes.c_char_p
lib.ep_sim_format_pot.argtypes = [vp, ctypes.c_int, ctypes.c_char_p, ctypes.c_int]
lib.ep_sim_tuner_note.argtypes = [vp, ctypes.c_char_p, ctypes.c_int]


def rd(p):
    w = wave.open(p)
    return np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(np.float32) / 32768


def load(p):
    d = open(p, "rb").read()
    s = lib.ep_sim_create()
    assert lib.ep_sim_load_wav(s, d, len(d)) == 0
    return s


def render(s):
    n = len(dry)
    b = (ctypes.c_float * n)()
    m = lib.ep_sim_render(s, b, n)
    return np.array(b[:m])


def state(s):
    st = (ctypes.c_float * 64)()
    lib.ep_sim_get_state(s, st)
    return list(st)


dry = rd(os.path.join(ROOT, "samples", "real_single_coil_riff.wav"))
names = [lib.ep_sim_effect_name(i).decode() for i in range(6)]
colors = ["#ff7a2a", "#ff3b6b", "#a64bff", "#1f8fff", "#00b39a", "#d4a000"]
wet = []
pots = []
for i in range(6):
    s = load(os.path.join(ROOT, "samples", "real_single_coil_riff.wav"))
    lib.ep_sim_set_effect(s, i)
    wet.append(render(s))
    txt = []
    b = ctypes.create_string_buffer(32)
    for p in range(3):
        lib.ep_sim_format_pot(s, p, b, 32)
        txt.append(b.value.decode())
    pots.append(txt)

# meter traces on the tuning-notes file: tuner runs pre-FX, level post-FX
tun_path = os.path.join(ROOT, "tests", "fixtures", "tuner_ref.wav")
s = load(tun_path)
lib.ep_sim_set_effect(s, 2)   # Octave Fuzz active
lib.ep_sim_set_loop(s, 0)
lib.ep_sim_set_playing(s, 1)
blk = 480
buf = (ctypes.c_float * blk)()
tt, hz, cents, rms, peak, notes = [], [], [], [], [], []
nb = ctypes.create_string_buffer(16)
done = 0
while done < int(9.0 * FS):
    lib.ep_sim_process_block(s, buf, blk)
    done += blk
    st = state(s)
    lib.ep_sim_tuner_note(s, nb, 16)
    tt.append(done / FS)
    hz.append(st[6] if st[9] else np.nan)
    rms.append(st[10])
    peak.append(st[11])
    notes.append(nb.value.decode() if st[9] else "")
tt = np.array(tt)

plt.rcParams.update({"font.size": 9, "axes.titlesize": 11, "axes.labelsize": 9})
fig = plt.figure(figsize=(18, 13), dpi=110)
gs = fig.add_gridspec(4, 6, height_ratios=[1.0, 1.0, 1.0, 1.25], hspace=0.55, wspace=0.45)
fig.suptitle("esp-pedal C11 DSP engine - 6 starter effects on real_single_coil_riff.wav (48 kHz), default knob settings",
             fontsize=15, fontweight="bold")

# row 0: dry + waveforms of first effects? Show dry waveform spanning
t = np.arange(len(dry)) / FS
for i in range(6):
    ax = fig.add_subplot(gs[0, i])
    ax.plot(t, dry, color="#555555", lw=0.5, alpha=0.55, label="dry in")
    ax.set_zorder(1)
    ax.plot(t, wet[i], color=colors[i], lw=0.4, alpha=0.9, label="wet out", zorder=0)
    ax.set_xlim(0.0, 3.0)
    ax.set_ylim(-1, 1)
    ax.set_title(names[i], color=colors[i], fontweight="bold")
    if i == 0:
        ax.set_ylabel("Waveform (0-3 s)\namplitude")
        ax.legend(loc="upper right", fontsize=7)
    ax.set_xlabel("time (s)")

# row 1: spectra
f = np.fft.rfftfreq(len(dry), 1 / FS)
def spec(x):
    seg = x[int(0.3 * FS):int(6.5 * FS)]
    X = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
    X = 20 * np.log10(X / X.max() + 1e-9)
    # smooth in log bands
    return X
fd = np.fft.rfftfreq(len(dry[int(0.3 * FS):int(6.5 * FS)]), 1 / FS)
Sd = spec(dry)
for i in range(6):
    ax = fig.add_subplot(gs[1, i])
    Sw = spec(wet[i])
    k = max(1, len(fd) // 1500)
    ax.semilogx(fd[1:], Sd[1:], color="#aaaaaa", lw=0.6, label="dry")
    ax.semilogx(fd[1:], Sw[1:], color=colors[i], lw=0.7, label="wet")
    ax.set_xlim(50, 16000)
    ax.set_ylim(-90, 3)
    ax.set_xlabel("frequency (Hz)")
    if i == 0:
        ax.set_ylabel("Spectrum\n(dB rel. peak)")
        ax.legend(loc="lower left", fontsize=7)
    cen_d = float((np.abs(np.fft.rfft(dry)) * f).sum() / np.abs(np.fft.rfft(dry)).sum())
    Swl = np.abs(np.fft.rfft(wet[i]))
    cen_w = float((Swl * f).sum() / Swl.sum())
    rms_w = 20 * np.log10(np.sqrt(np.mean(wet[i] ** 2)))
    ax.text(0.97, 0.95, "RMS %.1f dBFS\ncentroid %.0f Hz\n(dry %.0f Hz)" % (rms_w, cen_w, cen_d),
            transform=ax.transAxes, ha="right", va="top", fontsize=7.5,
            bbox=dict(fc="white", ec="#cccccc", alpha=0.85))

# row 2: transfer curves (static sine sweep amplitude) - input vs output instantaneous for a 110 Hz tone
ttone = np.arange(FS) / FS
for i in range(6):
    ax = fig.add_subplot(gs[2, i])
    amp = np.linspace(0.0, 1.0, FS) * 0.6
    x = (amp * np.sin(2 * np.pi * 110 * ttone)).astype(np.float32)
    s = lib.ep_sim_create()
    lib.ep_sim_load_wav  # keep
    a = (ctypes.c_float * FS)(*x)
    lib.ep_sim_load_samples.argtypes = [vp, ctypes.POINTER(ctypes.c_float), ctypes.c_int, ctypes.c_int]
    lib.ep_sim_load_samples(s, a, FS, FS)
    lib.ep_sim_set_effect(s, i)
    b = (ctypes.c_float * FS)()
    m = lib.ep_sim_render(s, b, FS)
    y = np.array(b[:m])
    sel = slice(FS // 2, FS)
    ax.plot(x[sel], y[sel], ",", color=colors[i], alpha=0.6)
    ax.plot([-0.6, 0.6], [-0.6, 0.6], color="#bbbbbb", lw=0.7, ls="--")
    ax.set_xlim(-0.65, 0.65)
    ax.set_ylim(-1.05, 1.05)
    ax.set_xlabel("input (110 Hz tone, rising level)")
    if i == 0:
        ax.set_ylabel("Transfer curve\noutput")
    ax.set_title("pots: " + " / ".join(pots[i]), fontsize=8)

# row 3: meters
ax = fig.add_subplot(gs[3, 0:3])
ax.plot(tt, hz, color="#1a9e3f", lw=1.6)
for k, nm in enumerate(["E2", "A2", "D3", "G3", "B3", "E4"]):
    ax.text(k * 1.5 + 0.75, 360, nm, ha="center", fontsize=10, fontweight="bold", color="#1a9e3f")
ax.set_ylim(60, 390)
ax.set_xlim(0, 9)
ax.set_xlabel("time (s)")
ax.set_ylabel("detected fundamental (Hz)")
ax.set_title("TUNER - always on, samples the pre-FX DRY input (Octave Fuzz active)", fontweight="bold")
ax.grid(alpha=0.3)
lvl_in = []

ax = fig.add_subplot(gs[3, 3:6])
ax.plot(tt, rms, color="#ff8a00", lw=1.4, label="RMS (post-FX)")
ax.plot(tt, peak, color="#d62728", lw=0.9, alpha=0.8, label="peak (post-FX)")
# dry input level for comparison
tdry = rd(tun_path)
win = blk
dl = [20 * np.log10(np.sqrt(np.mean(tdry[j:j + 2400] ** 2)) + 1e-9) for j in range(0, len(tdry) - 2400, blk)]
ax.plot(np.arange(len(dl)) * blk / FS + 2400 / FS, dl, color="#777777", lw=0.9, ls="--", label="dry input RMS (reference)")
ax.set_ylim(-70, 0)
ax.set_xlim(0, 9)
ax.set_xlabel("time (s)")
ax.set_ylabel("level (dBFS)")
ax.set_title("LEVEL - always on, samples the post-FX output after all effects", fontweight="bold")
ax.legend(loc="lower right", fontsize=8)
ax.grid(alpha=0.3)

fig.savefig(OUT, bbox_inches="tight")
print("wrote", OUT)
