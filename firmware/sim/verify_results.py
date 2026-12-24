#!/usr/bin/env python3
"""Verify esp-pedal simulator outputs and print a summary (used for the docs)."""
import os, wave
import numpy as np
from scipy.signal import find_peaks

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out")
FS = 48000


def rd(name):
    return np.genfromtxt(os.path.join(OUT, name), delimiter=",", names=True, dtype=None, encoding="utf-8")


def wav_check(name):
    w = wave.open(os.path.join(OUT, name))
    x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(float) / 32768
    return w.getframerate(), w.getnchannels(), len(x) / w.getframerate(), np.abs(x).max(), int(np.sum(~np.isfinite(x)))


print("== WAV files ==")
for f in sorted(os.listdir(OUT)):
    if f.endswith(".wav"):
        sr, ch, dur, pk, bad = wav_check(f)
        print(f"  {f:28s} {sr} Hz ch={ch} {dur:.2f} s peak={pk:.3f} nonfinite={bad}")

print("\n== Overdrive ==")
od = rd("overdrive.csv")
t, dry, wet = od["t"], od["dry"], od["wet"]
def crest(x):
    return np.abs(x).max() / np.sqrt(np.mean(x ** 2))
for a, b, lab in [(0.05, 1.5, "normal drive"), (1.6, 2.6, "Boost ON (FS_LEFT)"), (2.6, 3.0, "Boost + Bright (FS_RIGHT)")]:
    m = (t >= a) & (t < b)
    print(f"  {lab:26s} dry crest {crest(dry[m]):.2f}  wet crest {crest(wet[m]):.2f}  wet peak {np.abs(wet[m]).max():.3f}  wet RMS {np.sqrt(np.mean(wet[m]**2)):.3f}")
# spectrum: harmonic content
def spectrum(x):
    N = 1 << 16
    seg = x[:N] * np.hanning(min(len(x), N))[:N] if len(x) >= N else x
    S = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    fr = np.fft.rfftfreq(len(x), 1 / FS)
    return fr, S / S.max()
m = (t >= 0.2) & (t < 1.2)
fr, Sd = spectrum(dry[m]); _, Sw = spectrum(wet[m])
def band(fr, S, a, b):
    k = (fr >= a) & (fr < b)
    return np.sum(S[k] ** 2)
for a, b in [(1000, 3000), (3000, 8000), (8000, 16000)]:
    print(f"  energy {a//1000}-{b//1000} kHz relative to 0-1 kHz:  dry {10*np.log10(band(fr,Sd,a,b)/band(fr,Sd,20,1000)):+.1f} dB   wet {10*np.log10(band(fr,Sw,a,b)/band(fr,Sw,20,1000)):+.1f} dB")

print("\n== Delay ==")
d = rd("delay.csv")
t, dry, wet = d["t"], d["dry"], d["wet"]
def env(x, w=240):
    return np.sqrt(np.convolve(x ** 2, np.ones(w) / w, "same"))
ew = env(wet)
def peaks_between(a, b, h):
    idx = np.where((t >= a) & (t < b))[0]
    pk, _ = find_peaks(ew[idx], height=h, distance=int(0.06 * FS))
    return t[idx[pk]], ew[idx[pk]]
p, h = peaks_between(0.0, 0.95, 0.05)
print("  before tap (Time pot 200 ms): wet envelope peaks at", [round(float(x), 3) for x in p])
p, h = peaks_between(2.25, 3.2, 0.012)
print("  after tap tempo: wet envelope peaks at", [(round(float(a), 3), round(float(b), 3)) for a, b in zip(p, h)])
p, h = peaks_between(3.2, 4.1, 0.012)
print("  during freeze:", [(round(float(a), 3), round(float(b), 3)) for a, b in zip(p, h)])
st = np.genfromtxt(os.path.join(OUT, "delay_status.csv"), delimiter=",", dtype=str, encoding="utf-8")
for ts in [0.5, 1.6, 1.9, 2.6, 3.5, 4.3]:
    k = int(np.argmin(np.abs(st[:, 0].astype(float) - ts)))
    print(f"   status @ {ts:.1f}s: {st[k, -1]}")

print("\n== Tuner ==")
tn = np.genfromtxt(os.path.join(OUT, "tuner_status.csv"), delimiter=",", dtype=str, encoding="utf-8")
tt = tn[:, 0].astype(float); note = tn[:, 4]; cents = tn[:, 5].astype(float); fr = tn[:, 6].astype(float)
segs = [(0.05, 1.00, 110.000, "A2 in tune"), (1.10, 1.90, 110.000 * 2 ** (30 / 1200), "A2 +30 cents"),
        (2.00, 2.80, 110.000 * 2 ** (-20 / 1200), "A2 -20 cents"), (2.90, 3.70, 82.407, "E2"), (3.80, 4.60, 329.628, "E4")]
for a, b, ftrue, lab in segs:
    m = (tt > a + 0.35) & (tt < b - 0.05) & (fr > 0)
    fm = np.median(fr[m]); cm = np.median(cents[m])
    nn = note[m][-1]
    err = 1200 * np.log2(fm / ftrue)
    print(f"  {lab:14s} true {ftrue:8.3f} Hz  detected {fm:8.3f} Hz  note {nn:3s}  cents {cm:+6.2f}  error {err:+.2f} cents  (n={m.sum()}, spread {np.std(cents[m]):.2f})")
tl = rd("tuner_leds.csv")
for ts in [0.6, 1.6, 2.5, 4.3]:
    k = int(np.argmin(np.abs(tl["t"] - ts)))
    cols = []
    for i in range(8):
        r, g, b = tl[f"r{i}"][k], tl[f"g{i}"][k], tl[f"b{i}"][k]
        cols.append("." if max(r, g, b) < 20 else ("G" if g > r and g > b else ("R" if r > b else "B")))
    print(f"  LEDs @ {ts:.1f}s: {' '.join(cols)}")
