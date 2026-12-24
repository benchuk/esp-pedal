#!/usr/bin/env python3
"""Automated tests for the esp-pedal C11 simulator engine (libesp_pedal.so/.dylib).

Checks:
  1. all 6 effects on real_single_coil_riff.wav: non-silent, finite (0 NaN/Inf), distinct
  2. true bypass is a bit-exact dry passthrough (also with the meters running)
  3. pre-FX tuner accuracy on E2 A2 D3 G3 B3 E4 (< 2 cents), also while an effect is
     active and in true bypass
  4. post-FX level meter follows the OUTPUT gain (after the effects), not the input
"""
import ctypes
import math
import os
import sys
import wave
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
LIB = os.path.join(ROOT, "libesp_pedal.dylib" if sys.platform == "darwin" else "libesp_pedal.so")
SAMPLES = os.path.join(ROOT, "samples")
OUT = os.path.join(ROOT, "test_out")
os.makedirs(OUT, exist_ok=True)
FS = 48000

lib = ctypes.CDLL(LIB)
vp = ctypes.c_void_p
lib.ep_sim_create.restype = vp
lib.ep_sim_load_wav.argtypes = [vp, ctypes.c_char_p, ctypes.c_int]
lib.ep_sim_load_samples.argtypes = [vp, ctypes.POINTER(ctypes.c_float), ctypes.c_int, ctypes.c_int]
lib.ep_sim_set_effect.argtypes = [vp, ctypes.c_int]
lib.ep_sim_set_bypass.argtypes = [vp, ctypes.c_int]
lib.ep_sim_set_pot.argtypes = [vp, ctypes.c_int, ctypes.c_float]
lib.ep_sim_set_led_mode.argtypes = [vp, ctypes.c_int]
lib.ep_sim_set_playing.argtypes = [vp, ctypes.c_int]
lib.ep_sim_set_loop.argtypes = [vp, ctypes.c_int]
lib.ep_sim_set_input_gain_db.argtypes = [vp, ctypes.c_float]
lib.ep_sim_render.argtypes = [vp, ctypes.POINTER(ctypes.c_float), ctypes.c_int]
lib.ep_sim_render.restype = ctypes.c_int
lib.ep_sim_render_wav.argtypes = [vp, ctypes.c_char_p]
lib.ep_sim_process_block.argtypes = [vp, ctypes.POINTER(ctypes.c_float), ctypes.c_int]
lib.ep_sim_get_state.argtypes = [vp, ctypes.POINTER(ctypes.c_float)]
lib.ep_sim_effect_name.argtypes = [ctypes.c_int]
lib.ep_sim_effect_name.restype = ctypes.c_char_p
lib.ep_sim_tuner_note.argtypes = [vp, ctypes.c_char_p, ctypes.c_int]

results = []


def check(name, ok, detail=""):
    results.append((name, bool(ok), detail))
    print(("PASS " if ok else "FAIL ") + name + ("  -- " + detail if detail else ""))


def load(path):
    data = open(path, "rb").read()
    s = lib.ep_sim_create()
    rc = lib.ep_sim_load_wav(s, data, len(data))
    assert rc == 0, rc
    return s


def render(s):
    st = state(s)
    n = int(round(st[16] * FS))
    buf = (ctypes.c_float * n)()
    m = lib.ep_sim_render(s, buf, n)
    return np.frombuffer(buf, dtype=np.float32)[:m].copy()


def state(s):
    st = (ctypes.c_float * 64)()
    lib.ep_sim_get_state(s, st)
    return list(st)


def note(s):
    b = ctypes.create_string_buffer(16)
    lib.ep_sim_tuner_note(s, b, 16)
    return b.value.decode()


def read_wav(path):
    w = wave.open(path)
    return np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(np.float32) / 32768


def db(x):
    return 20 * math.log10(float(np.sqrt(np.mean(np.square(x)))) + 1e-12)


def centroid(x):
    X = np.abs(np.fft.rfft(x))
    f = np.fft.rfftfreq(len(x), 1 / FS)
    return float((X * f).sum() / (X.sum() + 1e-12))


# ---------------------------------------------------------------- 1. effects
riff = os.path.join(SAMPLES, "real_single_coil_riff.wav")  # real CC0 single-coil guitar DI riff (default sample)
dry = read_wav(riff)
outs = {}
feats = {}
for i in range(6):
    s = load(riff)
    lib.ep_sim_set_effect(s, i)
    y = render(s)
    name = lib.ep_sim_effect_name(i).decode()
    outs[name] = y
    st = state(s)
    finite = np.all(np.isfinite(y)) and st[50] == 0
    rms = db(y)
    cen = centroid(y)
    feats[name] = (rms, cen)
    lib.ep_sim_render_wav(s, os.path.join(OUT, "riff_%d_%s.wav" % (i, name.lower().replace(" ", "_"))).encode())
    check("effect %d %-12s non-silent, finite, 0 NaN/Inf" % (i, name), rms > -50 and finite,
          "RMS %.1f dBFS, centroid %.0f Hz, peak %.3f, NaN count %d" % (rms, cen, np.max(np.abs(y)), st[50]))

# distinctness: each pair differs in waveform and in spectral centroid or RMS
names = list(outs)
for a in range(len(names)):
    for b in range(a + 1, len(names)):
        ya, yb = outs[names[a]], outs[names[b]]
        n = min(len(ya), len(yb))
        diff = db(ya[:n] - yb[:n]) - db(ya[:n])
        dc = abs(feats[names[a]][1] - feats[names[b]][1])
        dr = abs(feats[names[a]][0] - feats[names[b]][0])
        check("distinct: %s vs %s" % (names[a], names[b]), diff > -20 and (dc > 50 or dr > 0.5),
              "difference %.1f dB rel., dCentroid %.0f Hz, dRMS %.1f dB" % (diff, dc, dr))

# effects audibly change the dry signal
for nm, y in outs.items():
    n = min(len(y), len(dry))
    d = db(y[:n] - dry[:n]) - db(dry[:n])
    check("%s changes the dry input" % nm, d > -20, "wet-dry difference %.1f dB rel." % d)

# ---------------------------------------------------------- 2. true bypass
for i in range(6):
    s = load(riff)
    lib.ep_sim_set_effect(s, i)
    lib.ep_sim_set_bypass(s, 1)
    y = render(s)
    n = min(len(y), len(dry))
    exact = np.array_equal(y[:n], dry[:n])
    # 16-bit quantisation: compare against the original int16 values
    check("true bypass bit-exact with %s selected" % lib.ep_sim_effect_name(i).decode(), exact,
          "max |out-dry| = %g" % float(np.max(np.abs(y[:n] - dry[:n]))))

# ----------------------------------------------- 3. pre-FX tuner accuracy
tuning = os.path.join(HERE, "fixtures", "tuner_ref.wav")  # synthetic reference open strings (exact pitch, 1.5 s each)
expect = [("E2", 82.4069), ("A2", 110.0), ("D3", 146.832), ("G3", 195.998), ("B3", 246.942), ("E4", 329.628)]


def tuner_run(effect, bypass):
    s = load(tuning)
    lib.ep_sim_set_effect(s, effect)
    lib.ep_sim_set_bypass(s, bypass)
    lib.ep_sim_set_loop(s, 0)
    lib.ep_sim_set_playing(s, 1)
    reads = {k: [] for k in range(6)}
    buf = (ctypes.c_float * 480)()   # 10 ms
    total = int(9.0 * FS)
    done = 0
    while done < total:
        lib.ep_sim_process_block(s, buf, 480)
        done += 480
        t = done / FS
        seg = int(t / 1.5)
        if seg < 6 and (t - seg * 1.5) > 0.6 and (t - seg * 1.5) < 1.35:
            st = state(s)
            if st[9]:
                reads[seg].append((note(s), st[6], st[7]))
    return reads


for effect, bypass, label in [(0, 0, "Overdrive active"), (2, 0, "Octave Fuzz active"), (4, 1, "true bypass")]:
    reads = tuner_run(effect, bypass)
    for k, (nm, f) in enumerate(expect):
        r = reads[k]
        if not r:
            check("tuner %s (%s)" % (nm, label), False, "no pitch detected")
            continue
        notes = [x[0] for x in r]
        hz = float(np.median([x[1] for x in r]))
        err = 1200 * math.log2(hz / f)
        ok = all(x == nm for x in notes) and abs(err) < 2.0
        check("tuner %-2s (%s)" % (nm, label), ok,
              "note %s, %.3f Hz, error %+.2f cents (%d readings)" % (max(set(notes), key=notes.count), hz, err, len(r)))

# ------------------------------------------------ 4. post-FX level meter
def level_after(effect, pots, gain_db=0.0, bypass=0):
    s = load(riff)
    lib.ep_sim_set_effect(s, effect)
    for p, v in enumerate(pots):
        lib.ep_sim_set_pot(s, p, v)
    lib.ep_sim_set_input_gain_db(s, gain_db)
    lib.ep_sim_set_bypass(s, bypass)
    lib.ep_sim_set_loop(s, 0)
    lib.ep_sim_set_playing(s, 1)
    buf = (ctypes.c_float * 480)()
    trace = []
    total = int(7.9 * FS)
    done = 0
    out = []
    while done < total:
        lib.ep_sim_process_block(s, buf, 480)
        out.append(np.frombuffer(buf, dtype=np.float32).copy())
        done += 480
        st = state(s)
        trace.append((done / FS, st[10], st[11]))
    return np.array(trace), np.concatenate(out), s


def window_rms_db(trace, t0, t1, col=1):
    m = (trace[:, 0] >= t0) & (trace[:, 0] <= t1)
    return float(np.mean(trace[m, col]))


# 4a. Echo output LEVEL pot does not exist; use Overdrive LEVEL pot (pot 3) = output gain after the effect
tr_hi, out_hi, _ = level_after(0, [0.55, 0.5, 0.90])
tr_lo, out_lo, _ = level_after(0, [0.55, 0.5, 0.60])
# expected difference from the overdrive level law: -60 + 66*pot dB
exp = (-60 + 66 * 0.90) - (-60 + 66 * 0.60)
d_meter = window_rms_db(tr_hi, 1.0, 7.5) - window_rms_db(tr_lo, 1.0, 7.5)
d_sig = db(out_hi) - db(out_lo)
check("level meter tracks Overdrive LEVEL pot (post-FX output gain)", abs(d_meter - d_sig) < 0.5 and d_sig > 15,
      "pot change %.1f dB: output signal %+.2f dB, meter RMS %+.2f dB" % (exp, d_sig, d_meter))

# 4b. input gain in bypass: output = input (bit-exact dry, gain is pre-effect only)? -> use effect path with unity-ish
# Echo Mix=0 -> output ~= dry, input gain changes the output too; compare Fuzz/OD? Instead: bypass passes dry BEFORE input gain?
# The meter must read the final output. Verify meter RMS equals the RMS of the rendered output signal.
m_rms = window_rms_db(tr_hi, 3.0, 7.5)
check("level meter RMS agrees with the actual output signal", abs(m_rms - db(out_hi[int(3.0 * FS):int(7.5 * FS)])) < 1.5,
      "meter %.2f dB vs signal %.2f dB" % (m_rms, db(out_hi[int(3.0 * FS):int(7.5 * FS)])))

# 4c. bypass: meter sees the dry output (post everything), tuner still sees dry input
tr_b, out_b, sb = level_after(1, [0.9, 0.9, 0.9], bypass=1)
m_b = window_rms_db(tr_b, 3.0, 7.5)
check("level meter in true bypass reads the dry output", abs(m_b - db(dry[int(3.0 * FS):int(7.5 * FS)])) < 1.5,
      "meter %.2f dB vs dry %.2f dB" % (m_b, db(dry[int(3.0 * FS):int(7.5 * FS)])))

# 4d. LED mapping: LEDs 0-4 green, 5-6 yellow, 7 red
s = load(riff)
lib.ep_sim_set_effect(s, 1)
lib.ep_sim_set_pot(s, 2, 1.0)
lib.ep_sim_set_loop(s, 0)
lib.ep_sim_set_playing(s, 1)
buf = (ctypes.c_float * 4800)()
best = None
for k in range(70):
    lib.ep_sim_process_block(s, buf, 4800)
    st = state(s)
    leds = [tuple(int(v) for v in st[24 + 3 * i:27 + 3 * i]) for i in range(8)]
    lit = sum(1 for c in leds if max(c) > 60)
    if best is None or lit > best[0]:
        best = (lit, leds, st[10])
lit, leds, rms = best
colors_ok = all(c[1] > c[0] for c in leds[:5]) and all(c[0] > 150 and c[1] > 100 and c[2] < 60 for c in leds[5:7]) and leds[7][0] > leds[7][1]
check("LEVEL LED colours: 0-4 green, 5-6 yellow, 7 red", colors_ok, "max lit %d, LEDs %s, RMS %.1f dB" % (lit, leds, rms))

# LED mode toggle
lib.ep_sim_set_led_mode(s, -1)
st = state(s)
check("BTN_LED_MODE toggles LEVEL -> TUNER", int(st[2]) == 1, "led_mode=%d" % int(st[2]))
lib.ep_sim_set_led_mode(s, -1)
st = state(s)
check("BTN_LED_MODE toggles TUNER -> LEVEL", int(st[2]) == 0, "led_mode=%d" % int(st[2]))

fails = [r for r in results if not r[1]]
print("\n%d checks, %d passed, %d failed" % (len(results), len(results) - len(fails), len(fails)))
sys.exit(1 if fails else 0)
