#!/usr/bin/env python3
"""LEGACY: synthesize Karplus-Strong guitar test signals for the esp-pedal simulator (pure numpy).

The simulator now ships real CC0 electric-guitar DI recordings in samples/
(see samples/SOURCES.md and tools/make_real_guitar_samples.py). This script is kept
only to regenerate the synthetic tuner reference fixture tests/fixtures/tuner_ref.wav;
its output goes to tools/synth_legacy/ so it never overwrites the real samples.

Outputs (48 kHz, 16-bit mono) into tools/synth_legacy/:
  guitar_riff_clean.wav   - palm-muted / open-note rock riff on the low strings
  guitar_chords.wav       - strummed open chords (E, A, D, G) with pick noise
  guitar_tuning_notes.wav - the six open strings E2 A2 D3 G3 B3 E4, one after another
"""
import os
import wave
import numpy as np

FS = 48000
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "synth_legacy")
NOTE = {"E2": 82.4069, "A2": 110.0, "D3": 146.832, "G3": 195.998, "B3": 246.942, "E4": 329.628}


def midi_hz(m):
    return 440.0 * 2 ** ((m - 69) / 12)


def pluck(freq, dur, rng, decay=2.5, bright=0.5, pick=0.3):
    """Extended Karplus-Strong: filtered excitation, fractional-delay tuning,
    frequency-dependent decay (highs die faster), slight pick-position comb."""
    n = int(dur * FS)
    # the loop filter (average + damping, plus linear-interp fractional delay)
    # adds delay; compensate so the sounding pitch is exact
    period = FS / freq - 0.5
    N = int(period)
    frac = period - N
    # excitation: noise burst, low-passed depending on brightness (finger vs pick)
    exc = rng.standard_normal(N)
    k = max(1, int((1.0 - bright) * 6) + 1)
    exc = np.convolve(exc, np.ones(k) / k, mode="same")
    # pick position comb filter
    pp = max(1, int(N * pick))
    exc = exc - 0.6 * np.concatenate([np.zeros(pp), exc[:-pp]])
    buf = exc / (np.max(np.abs(exc)) + 1e-9)
    out = np.zeros(n + N + 2)
    # loop filter: averaging + damping; decay factor
    g = np.exp(-1.0 / (decay * freq))
    damp = 0.5 - 0.15 * bright
    prev = 0.0
    idx = 0
    ring = np.concatenate([buf, np.zeros(2)])
    L = N
    for i in range(len(out)):
        out[i] = ring[idx]
        nxt = (idx + 1) % L
        # fractional delay via linear interpolation with neighbour
        a = ring[idx]
        b = ring[nxt]
        v = (1 - frac) * a + frac * b
        y = g * ((1 - damp) * v + damp * prev)
        prev = v
        ring[idx] = y
        idx = nxt
    y = out[:n]
    # pluck attack transient
    atk = int(0.0015 * FS)
    y[:atk] *= np.linspace(0, 1, atk)
    return y


def body(x):
    """Gentle guitar body / amp-ish colour: HP 70 Hz, slight presence dip shaping."""
    # simple one-pole HP
    a = np.exp(-2 * np.pi * 70 / FS)
    y = np.zeros_like(x)
    px = py = 0.0
    for i in range(len(x)):
        py = x[i] - px + a * py
        px = x[i]
        y[i] = py
    return y


def add(dst, src, t):
    i = int(t * FS)
    j = min(len(dst), i + len(src))
    if i < len(dst):
        dst[i:j] += src[: j - i]


def fade_out(x, sec=0.05):
    k = int(sec * FS)
    x[-k:] *= np.linspace(1, 0, k)
    return x


def normalize(x, peak=0.5):
    return x / (np.max(np.abs(x)) + 1e-12) * peak


def write(name, x):
    os.makedirs(OUT, exist_ok=True)
    p = os.path.join(OUT, name)
    pcm = np.clip(x, -1, 1)
    pcm = (pcm * 32767).astype("<i2")
    with wave.open(p, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(FS)
        w.writeframes(pcm.tobytes())
    print("wrote", p, "%.2f s" % (len(x) / FS))


def riff():
    rng = np.random.default_rng(7)
    bpm = 112
    e = 60.0 / bpm / 2  # eighth note
    # (semitones above E2, eighth-lengths, palm mute)
    seq = [(0, 1, 1), (0, 1, 1), (3, 1, 1), (0, 1, 1), (5, 1, 1), (0, 1, 1), (6, 1, 0), (5, 1, 0),
           (0, 1, 1), (0, 1, 1), (3, 1, 1), (0, 1, 1), (7, 2, 0), (5, 1, 0), (3, 1, 0),
           (0, 2, 0), (3, 1, 1), (5, 1, 1), (0, 4, 0)]
    total = sum(s[1] for s in seq) * e + 1.5
    out = np.zeros(int(total * FS))
    t = 0.05
    for semi, ln, mute in seq:
        f = midi_hz(40 + semi)
        dur = ln * e * (0.55 if mute else 1.6) + 0.3
        note = pluck(f, dur, rng, decay=0.35 if mute else 3.0, bright=0.35 if mute else 0.6)
        add(out, note * (0.8 if mute else 1.0), t)
        t += ln * e
    return normalize(fade_out(body(out)), 0.45)


def chords():
    rng = np.random.default_rng(11)
    shapes = {
        "E": [40, 47, 52, 56, 59, 64],
        "A": [45, 52, 57, 61, 64],
        "D": [50, 57, 62, 66],
        "G": [43, 47, 50, 55, 59, 67],
    }
    order = ["E", "A", "D", "G", "E", "A"]
    step = 1.4
    out = np.zeros(int((len(order) * step + 1.5) * FS))
    t = 0.05
    for name in order:
        for k, m in enumerate(shapes[name]):
            note = pluck(midi_hz(m), step * 1.3, rng, decay=3.5, bright=0.55, pick=0.2 + 0.05 * k)
            add(out, note * 0.55, t + 0.018 * k)
        t += step
    return normalize(fade_out(body(out)), 0.5)


def harmonic_note(freq, dur, rng):
    """Plucked-string-like additive note with an exactly known fundamental."""
    n = int(dur * FS)
    t = np.arange(n) / FS
    y = np.zeros(n)
    for h in range(1, 14):
        if h * freq > 9000:
            break
        amp = 1.0 / h ** 1.1
        dec = np.exp(-t * (0.6 + 0.35 * h))
        y += amp * dec * np.sin(2 * np.pi * h * freq * t + rng.uniform(0, 2 * np.pi))
    atk = int(0.003 * FS)
    y[:atk] *= np.linspace(0, 1, atk)
    y += 0.01 * rng.standard_normal(n) * np.exp(-t * 60)  # pick click
    return y


def tuning():
    rng = np.random.default_rng(3)
    names = ["E2", "A2", "D3", "G3", "B3", "E4"]
    seg = 1.5
    out = np.zeros(int(len(names) * seg * FS))
    for k, nm in enumerate(names):
        note = harmonic_note(NOTE[nm], seg - 0.08, rng)
        note = fade_out(note, 0.06)
        add(out, note, k * seg)
    return normalize(out, 0.4)


if __name__ == "__main__":
    write("guitar_riff_clean.wav", riff())
    write("guitar_chords.wav", chords())
    write("guitar_tuning_notes.wav", tuning())
