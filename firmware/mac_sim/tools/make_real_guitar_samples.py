#!/usr/bin/env python3
"""Convert the downloaded CC0 real electric-guitar DI recordings into the
simulator sample set (48 kHz, 16-bit PCM, mono).

Inputs (downloaded sources, see samples/SOURCES.md):
  <src>/jam/guitar_jam_train_518.wav   GuitarJam, single-coil electric guitar DI  (riff)
  <src>/fs/453384_5859881.mp3          Freesound 453384, humbucker/P90 electric guitar DI (chords)
  <src>/jam/guitar_jam_train_280.wav   GuitarJam, single-coil electric guitar DI  (lead)
  <src>/fp/<NOTE>_s<n>_0k.wav          FreePats electric-guitar-FSBS-direct (open strings)

Usage: python3 tools/make_real_guitar_samples.py [/tmp/gtr]
Only numpy + ffmpeg are required.
"""
import os
import subprocess
import sys
import wave

import numpy as np

SRC = sys.argv[1] if len(sys.argv) > 1 else "/tmp/gtr"
OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "samples")
FS = 48000
PEAK_DB = -4.0
RMS_DB = -16.0


def load(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-f", "f32le", "-ac", "1",
                          "-ar", str(FS), "-af", "aresample=resampler=soxr:precision=28", "-"],
                         capture_output=True, check=True).stdout
    x = np.frombuffer(raw, dtype=np.float32).astype(np.float64)
    return x - x.mean()  # remove DC


def cut(x, t0, t1, fade_in=0.015, fade_out=0.020):
    y = x[int(round(t0 * FS)):int(round(t1 * FS))].copy()
    ni, no = int(fade_in * FS), int(fade_out * FS)
    y[:ni] *= 0.5 - 0.5 * np.cos(np.pi * np.arange(ni) / ni)
    y[-no:] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(no) / no)
    return y


def normalize(y):
    """Scale to -4 dBFS peak; if that leaves RMS above -16 dBFS, scale to -16 dBFS RMS."""
    g_peak = 10 ** (PEAK_DB / 20) / np.max(np.abs(y))
    g_rms = 10 ** (RMS_DB / 20) / np.sqrt(np.mean(y ** 2))
    return y * min(g_peak, g_rms)


def write(name, y):
    pcm = np.clip(np.round(y * 32767.0), -32768, 32767).astype("<i2")
    path = os.path.join(OUT, name)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(FS)
        w.writeframes(pcm.tobytes())
    p = pcm.astype(np.float64) / 32768.0
    print("%-28s %6.3f s  peak %6.2f dBFS  rms %6.2f dBFS" % (
        name, len(p) / FS, 20 * np.log10(np.max(np.abs(p))), 20 * np.log10(np.sqrt(np.mean(p ** 2)))))


os.makedirs(OUT, exist_ok=True)

# 1. Riff (default): first phrase 0.43 s .. gap at 9.70-9.85 s
riff = load(os.path.join(SRC, "jam", "guitar_jam_train_518.wav"))
write("real_single_coil_riff.wav", normalize(cut(riff, 0.430, 9.830, 0.012, 0.020)))

# 2. Chords & arpeggio: onset ~0.10 s, natural decay ends ~10.45 s
ch = load(os.path.join(SRC, "fs", "453384_5859881.mp3"))
write("real_humbucker_chords.wav", normalize(cut(ch, 0.080, 10.450, 0.010, 0.060)))

# 3. Lead melody: starts at 0, phrase gap at 10.40-10.55 s
lead = load(os.path.join(SRC, "jam", "guitar_jam_train_280.wav"))
write("real_clean_lead.wav", normalize(cut(lead, 0.120, 10.520, 0.015, 0.030)))

# 4. Open strings E2 A2 D3 G3 B3 E4, 1.5 s each (takes closest to pitch)
takes = ["E2_s1_04", "A2_s2_03", "D3_s3_01", "G3_s4_04", "B3_s5_02", "E4_s6_01"]
notes = []
for t in takes:
    x = load(os.path.join(SRC, "fp", t + ".wav"))
    on = int(np.argmax(np.abs(x) > 0.05 * np.max(np.abs(x))))
    seg = cut(x, max(0.0, on / FS - 0.004), on / FS - 0.004 + 1.5, 0.002, 0.040)
    seg = seg / np.max(np.abs(seg))  # equal peak per string before overall normalisation
    notes.append(seg)
write("real_open_strings.wav", normalize(np.concatenate(notes)))
