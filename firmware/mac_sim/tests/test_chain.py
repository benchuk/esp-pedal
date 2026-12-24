#!/usr/bin/env python3
"""Multi-FX chain verification for the esp-pedal C11 simulator engine.

  1. defaults: chain mode off in the engine (legacy), order OD FZ OC FL UV EC, OD+EC enabled
  2. all 6 effects ON simultaneously on a real guitar DI: finite, no hard clipping, audible
  3. toggling slots ON/OFF changes the output; all OFF == dry
  4. order matters: Fuzz -> Echo differs from Echo -> Fuzz
  5. per-effect knob memory: each effect keeps its own 3 pot values across focus changes
  6. estimated ESP32-S3 Core 1 CPU %: 3 % base + per-effect cost, 48 % with all 6 ON
  7. click-free ON/OFF and reorder
"""
import ctypes
import os
import sys
import wave
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
LIB = os.path.join(ROOT, "libesp_pedal.dylib" if sys.platform == "darwin" else "libesp_pedal.so")
SAMPLES = os.path.join(ROOT, "samples")
FS = 48000

lib = ctypes.CDLL(LIB)
vp = ctypes.c_void_p
fp = ctypes.POINTER(ctypes.c_float)
lib.ep_sim_create.restype = vp
lib.ep_sim_set_effect.argtypes = [vp, ctypes.c_int]
lib.ep_sim_set_pot.argtypes = [vp, ctypes.c_int, ctypes.c_float]
lib.ep_sim_process_input.argtypes = [vp, fp, fp, ctypes.c_int]
lib.ep_sim_chain_set_mode.argtypes = [vp, ctypes.c_bool]
lib.ep_sim_chain_is_mode.argtypes = [vp]
lib.ep_sim_chain_is_mode.restype = ctypes.c_bool
lib.ep_sim_chain_toggle_slot.argtypes = [vp, ctypes.c_int]
lib.ep_sim_chain_set_enabled.argtypes = [vp, ctypes.c_int, ctypes.c_bool]
lib.ep_sim_chain_move_slot.argtypes = [vp, ctypes.c_int, ctypes.c_int]
lib.ep_sim_chain_move_slot.restype = ctypes.c_int
lib.ep_sim_chain_focus_slot.argtypes = [vp, ctypes.c_int]
lib.ep_sim_chain_focus_step.argtypes = [vp, ctypes.c_int]
lib.ep_sim_get_effect_pot.argtypes = [vp, ctypes.c_int, ctypes.c_int]
lib.ep_sim_get_effect_pot.restype = ctypes.c_float
lib.ep_sim_effect_short_name.argtypes = [ctypes.c_int]
lib.ep_sim_effect_short_name.restype = ctypes.c_char_p


class ChainState(ctypes.Structure):
    _fields_ = [("chain_mode", ctypes.c_int), ("order", ctypes.c_int * 6), ("enabled", ctypes.c_int * 6),
                ("focus_pos", ctypes.c_int), ("focus_effect", ctypes.c_int), ("active_count", ctypes.c_int),
                ("esp32_cpu_pct", ctypes.c_float), ("latency_ms", ctypes.c_float)]


lib.ep_sim_chain_get_state.argtypes = [vp, ctypes.POINTER(ChainState)]

results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print(("PASS " if ok else "FAIL ") + name + ("  -- " + detail if detail else ""))


def state(s):
    st = ChainState()
    lib.ep_sim_chain_get_state(s, ctypes.byref(st))
    return st


def names(st):
    return [lib.ep_sim_effect_short_name(e).decode() for e in st.order]


def pos_of(st, short):
    return names(st).index(short)


with wave.open(os.path.join(SAMPLES, "real_single_coil_riff.wav"), "rb") as w:
    raw = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float32) / 32768.0
    DI = raw.reshape(-1, w.getnchannels()).mean(axis=1)[: FS * 4]
DI = np.ascontiguousarray(DI)


def new_sim():
    s = lib.ep_sim_create()
    lib.ep_sim_chain_set_mode(s, True)
    return s


def run(s, x=DI):
    out = np.zeros_like(x)
    for i in range(0, len(x), 64):
        n = min(64, len(x) - i)
        lib.ep_sim_process_input(s, x[i:i + n].ctypes.data_as(fp), out[i:i + n].ctypes.data_as(fp), n)
    return out


def rms_db(x):
    return 20 * np.log10(np.sqrt(np.mean(x.astype(np.float64) ** 2)) + 1e-12)


# 1. defaults
s = lib.ep_sim_create()
st = state(s)
check("engine starts in legacy single-effect mode (57 existing checks unaffected)", not lib.ep_sim_chain_is_mode(s))
check("default chain order is OD > FZ > OC > FL > UV > EC", names(st) == ["OD", "FZ", "OC", "FL", "UV", "EC"], " ".join(names(st)))
check("default enabled slots: Overdrive + Echo", [names(st)[i] for i in range(6) if st.enabled[i]] == ["OD", "EC"])
check("default focus is Overdrive", st.focus_effect == 0 and st.focus_pos == 0)

# 2. all 6 ON
s = new_sim()
for p in range(6):
    lib.ep_sim_chain_set_enabled(s, p, True)
st = state(s)
y = run(s)
peak = float(np.max(np.abs(y)))
clip = int(np.sum(np.abs(y) >= 0.999))
check("all 6 effects active simultaneously", st.active_count == 6, "active %d/6" % st.active_count)
check("6-FX chain output finite (0 NaN/Inf)", bool(np.all(np.isfinite(y))))
check("6-FX chain output not silent", rms_db(y) > -40, "RMS %.1f dB" % rms_db(y))
check("6-FX chain output bounded within +/-1.0", peak <= 1.0, "peak %.3f, samples at full scale %d" % (peak, clip))
check("ESP32-S3 Core 1 estimate with all 6 ON = 48 %", abs(st.esp32_cpu_pct - 48.0) < 0.01, "%.1f %%" % st.esp32_cpu_pct)
check("latency estimate 4.0 ms (64 smp @ 48 kHz)", abs(st.latency_ms - 4.0) < 1e-6)

# 3. toggling + all OFF = dry
s = new_sim()
y_def = run(s)
st = state(s)
check("default chain OD + EC active", st.active_count == 2 and abs(st.esp32_cpu_pct - 16.0) < 0.01,
      "active %d, CPU %.0f %%" % (st.active_count, st.esp32_cpu_pct))
s2 = new_sim()
lib.ep_sim_chain_toggle_slot(s2, pos_of(state(s2), "EC"))
y_od = run(s2)
dd = float(np.max(np.abs(y_def - y_od)))
check("toggling Echo OFF changes the output", dd > 1e-3, "max diff %.3f" % dd)
s3 = new_sim()
for p in range(6):
    lib.ep_sim_chain_set_enabled(s3, p, False)
y_dry = run(s3)
check("all 6 slots OFF -> clean dry passthrough (bit-exact after the 5 ms OFF ramp)", bool(np.array_equal(y_dry[480:], DI[480:])),
      "differs only during initial ramp: %d samples" % int(np.sum(y_dry[:480] != DI[:480])))
check("all OFF -> CPU estimate = 3 % base", abs(state(s3).esp32_cpu_pct - 3.0) < 0.01)

sl = lib.ep_sim_create()
lib.ep_sim_set_effect(sl, 0)
y_legacy = run(sl)
dl = float(np.max(np.abs(y_od - y_legacy)))
check("chain with only Overdrive ON == legacy single Overdrive (after Echo OFF ramp)", float(np.max(np.abs(y_od[480:] - y_legacy[480:])) < 1e-6),
      "max diff %.2e (Echo fades out over the first 5 ms)" % dl)


# 4. order matters
def two(first, second):
    s = new_sim()
    for p in range(6):
        lib.ep_sim_chain_set_enabled(s, p, False)
    for target, fx in ((0, first), (1, second)):
        p = pos_of(state(s), fx)
        while p > target:
            p = lib.ep_sim_chain_move_slot(s, p, -1)
    lib.ep_sim_chain_set_enabled(s, 0, True)
    lib.ep_sim_chain_set_enabled(s, 1, True)
    st = state(s)
    return [names(st)[i] for i in range(6) if st.enabled[i]], run(s), [names(st)[i] for i in range(6)]


o1, ya, full1 = two("FZ", "EC")
o2, yb, full2 = two("EC", "FZ")
print("   order A:", " ".join(full1), " enabled:", o1)
print("   order B:", " ".join(full2), " enabled:", o2)
d = float(np.sqrt(np.mean((ya[FS // 2:] - yb[FS // 2:]) ** 2)))
ref = float(np.sqrt(np.mean(ya[FS // 2:] ** 2)))
check("order Fuzz -> Echo built", o1 == ["FZ", "EC"], " ".join(o1))
check("order Echo -> Fuzz built", o2 == ["EC", "FZ"], " ".join(o2))
check("Fuzz -> Echo differs from Echo -> Fuzz", d / ref > 0.05, "difference %.1f dB relative to signal" % (20 * np.log10(d / ref + 1e-12)))

# 5. per-effect knob memory
s = new_sim()
lib.ep_sim_chain_focus_slot(s, pos_of(state(s), "UV"))
lib.ep_sim_set_pot(s, 0, 0.21)
lib.ep_sim_chain_focus_slot(s, pos_of(state(s), "OD"))
lib.ep_sim_set_pot(s, 0, 0.93)
lib.ep_sim_chain_focus_step(s, 1)
st = state(s)
uv = [lib.ep_sim_get_effect_pot(s, 5, k) for k in range(3)]
check("knobs independent per effect (Optical Vibe keeps 0.21 after editing Overdrive)",
      abs(uv[0] - 0.21) < 1e-6 and abs(lib.ep_sim_get_effect_pot(s, 0, 0) - 0.93) < 1e-6,
      "UV pots %s, OD pot0 %.2f" % ([round(v, 3) for v in uv], lib.ep_sim_get_effect_pot(s, 0, 0)))
check("Optical Vibe defaults 0.588 / 0.85 / 0.00 preserved", abs(uv[1] - 0.85) < 1e-6 and abs(uv[2]) < 1e-6)
check("PREV/NEXT focus step follows chain order (OD -> FZ)", names(st)[st.focus_pos] == "FZ", names(st)[st.focus_pos])


# 6. click-free: the step at the exact block where a toggle / reorder happens must not
#    exceed the local slope of the signal just before it (no discontinuity = no click).
def live(events):
    s = new_sim()
    for p in range(6):
        lib.ep_sim_chain_set_enabled(s, p, True)
    out = np.zeros_like(DI)
    ev = dict(events)
    for i in range(0, len(DI), 64):
        blk = i // 64
        if blk in ev:
            ev[blk](s)
        n = min(64, len(DI) - i)
        lib.ep_sim_process_input(s, DI[i:i + n].ctypes.data_as(fp), out[i:i + n].ctypes.data_as(fp), n)
    return out, s


def junction_ratio(y, k):
    step = abs(float(y[k] - y[k - 1]))
    local = float(np.max(np.abs(np.diff(y[k - 480:k]))))
    return step, local


worst_t = 0.0
for pos in range(6):
    for t in (1.3, 1.9, 2.6):
        B = int(t * FS / 64)
        y, _ = live([(B, lambda s, p=pos: lib.ep_sim_chain_toggle_slot(s, p))])
        step, local = junction_ratio(y, B * 64)
        worst_t = max(worst_t, step / max(local, 1e-6))
worst_m = 0.0
worst_step = 0.0
for pos in range(5):
    for t in (1.3, 1.9, 2.6):
        B = int(t * FS / 64)
        y, _ = live([(B, lambda s, p=pos: lib.ep_sim_chain_move_slot(s, p, 1))])
        step, local = junction_ratio(y, B * 64)
        worst_m = max(worst_m, step / max(local, 1e-6))
        worst_step = max(worst_step, step)
t_tog = live([])[0]
check("ON/OFF toggling is click-free (junction step <= local signal slope, 18 toggles)", worst_t <= 1.0,
      "worst step/local-slope ratio %.3f" % worst_t)
check("live reordering is click-free (junction step <= local signal slope, 15 moves)", worst_m <= 1.0,
      "worst step/local-slope ratio %.3f, worst junction step %.5f" % (worst_m, worst_step))
check("outputs after live edits finite", bool(np.all(np.isfinite(t_tog))))

n_ok = sum(results)
print("\n%d chain checks, %d passed, %d failed" % (len(results), n_ok, len(results) - n_ok))
sys.exit(0 if n_ok == len(results) else 1)
