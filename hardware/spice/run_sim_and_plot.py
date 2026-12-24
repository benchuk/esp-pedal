#!/usr/bin/env python3
"""esp-pedal Step 3 - analog front-end SPICE verification driver.

Runs ngspice (-b -D ngbehavior=psa) on copies of afe_complete.cir with added
analysis blocks, then writes three 300-DPI English plots to ../../media/ and a
JSON summary (afe_results.json) next to this script.

Usage:  python3 run_sim_and_plot.py
"""
import json, os, re, subprocess, tempfile
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
NET = os.path.join(HERE, "afe_complete.cir")
MEDIA = os.path.normpath(os.path.join(HERE, "..", "..", "media"))
WORK = tempfile.mkdtemp(prefix="afe_sim_")
os.makedirs(MEDIA, exist_ok=True)

FS_VRMS = 1.0                    # ES8388 full-scale = AVDD/3.3 Vrms at AVDD = 3.3 V
FS_VPP = FS_VRMS * 2 * np.sqrt(2)  # 2.828 Vpp
NG = ["ngspice", "-b", "-D", "ngbehavior=psa"]

BASE = open(NET).read().replace(".include models/tl07xh_ng.lib", ".include " + os.path.join(HERE, "models", "tl07xh_ng.lib"))
assert re.search(r"^C8\s+oc_b\s+vref\s+820p", BASE, re.M), "C8 is not 820p"


def run(ctrl, tag, src_replace=None):
    """Run base netlist with an extra .control block; return log text."""
    s = BASE
    if src_replace:
        s = s.replace("VG    gsrc 0 DC 0 AC 1 SIN(0 0.15 1k)", src_replace)
    s = s.replace(".end\n", ".control\n" + ctrl + "\n.endc\n.end\n")
    cir = os.path.join(WORK, tag + ".cir")
    open(cir, "w").write(s)
    p = subprocess.run(NG + [cir], capture_output=True, text=True, cwd=WORK)
    log = p.stdout + p.stderr
    bad = [l for l in log.splitlines() if re.search(r"error|aborted|singular|timestep too small", l, re.I)]
    if p.returncode != 0 or bad:
        raise RuntimeError(f"ngspice problem in {tag}: rc={p.returncode}\n" + "\n".join(bad) + log[-2000:])
    return log


def rd(name):
    return np.loadtxt(os.path.join(WORK, name))


def interp_db(f, y, fx):
    return float(np.interp(np.log10(fx), np.log10(f), y))


def cutoff(f, y, ref):
    """First frequency above the mid-band where y drops 3 dB below ref (log interp)."""
    idx = np.where((f > 1000) & (y <= ref - 3))[0]
    if len(idx) == 0:
        return None
    i = idx[0]
    lf = np.interp(ref - 3, [y[i], y[i - 1]], [np.log10(f[i]), np.log10(f[i - 1])])
    return float(10 ** lf)


def lowcut(f, y, ref):
    idx = np.where((f < 1000) & (y <= ref - 3))[0]
    if len(idx) == 0:
        return None
    i = idx[-1]
    lf = np.interp(ref - 3, [y[i], y[i + 1]], [np.log10(f[i]), np.log10(f[i + 1])])
    return float(10 ** lf)


# ------------------------------------------------------------------ AC analysis
run("""ac dec 400 5 200k
wrdata ac.txt v(gsrc) v(jin) v(buf) v(lpf_o) v(lin1) v(lout1) v(rec_o) v(jout) i(vg)
""", "ac")
d = rd("ac.txt")
f = d[:, 0]
col = lambda k: d[:, 3 * k + 1] + 1j * d[:, 3 * k + 2]  # wrdata: freq, re, im per vector
gsrc, jin, buf, lpf_o, lin1, lout1, rec_o, jout, ivg = [col(k) for k in range(9)]
db = lambda x: 20 * np.log10(np.abs(x))

loop_db = db(jout / gsrc)                 # full loop, source to output jack
inj_db = db(jout / jin)                   # full loop, jack tip to jack tip
instage_db = db(lin1 / jin)               # input stage: jack -> ES8388 LIN1
outstage_db = db(jout / lout1)            # output stage: DAC out -> output jack

FREQS = [20, 82, 1000, 18000, 24000, 48000]
ac = {}
for name, y in [("full_loop_v_out_over_v_in", loop_db), ("input_stage_lin1_over_jin", instage_db),
                ("output_stage_jout_over_lout1", outstage_db)]:
    ref = interp_db(f, y, 1000)
    ac[name] = {f"{fx}Hz_dB": round(interp_db(f, y, fx), 3) for fx in FREQS}
    ac[name].update({f"{fx}Hz_rel_1kHz_dB": round(interp_db(f, y, fx) - ref, 3) for fx in FREQS})
    ac[name]["high_-3dB_Hz"] = round(cutoff(f, y, ref) or float("nan"), 0)
    lc = lowcut(f, y, ref)
    ac[name]["low_-3dB_Hz"] = round(lc, 3) if lc else None
band = (f >= 20) & (f <= 18000)
ref_loop = interp_db(f, loop_db, 1000)
ac["full_loop_flatness_20Hz_18kHz_dB"] = round(float(loop_db[band].max() - loop_db[band].min()), 3)
ac["full_loop_unity_gain_error_1kHz_dB"] = round(ref_loop, 3)
ac["full_loop_gain_1kHz_linear"] = round(float(10 ** (ref_loop / 20)), 4)

# ------------------------------------------------------------------ input impedance
zin = np.abs(jin / ivg)
zin_ac = {}
for fx in [20, 82, 1000, 5000, 10000, 20000]:
    zin_ac[f"{fx}Hz_ohm"] = round(float(10 ** np.interp(np.log10(fx), np.log10(f), np.log10(zin))), 0)
zg = np.abs(gsrc / ivg)  # incl. 10 ohm source resistor, negligible

# ------------------------------------------------------------------ transient / headroom
def tran(vpp, tag):
    amp = vpp / 2
    run(f"""tran 0.5u 12m 0 0.5u
wrdata {tag}.txt v(gsrc) v(lin1) v(lpf_o) v(buf) v(rec_o) v(jout)
""", tag, src_replace=f"VG    gsrc 0 DC 0 AC 1 SIN(0 {amp:.6g} 1k)")
    t = rd(f"{tag}.txt")
    tt = t[:, 0]
    sig = {n: t[:, 2 * k + 1] for k, n in enumerate(["gsrc", "lin1", "lpf_o", "buf", "rec_o", "jout"])}
    return tt, sig


def thd_pct(tt, x, f0=1000.0, t0=6e-3, t1=12e-3, nh=10):
    """THD (%) from a uniformly resampled window of integer periods."""
    n = 6000
    tu = np.linspace(t0, t1, n, endpoint=False)
    xu = np.interp(tu, tt, x)
    xu = xu - xu.mean()
    X = np.abs(np.fft.rfft(xu * np.hanning(n)))
    fr = np.fft.rfftfreq(n, (t1 - t0) / n)
    def amp(k):
        c = np.argmin(np.abs(fr - k * f0))
        return np.sqrt(np.sum(X[max(c - 3, 0):c + 4] ** 2))
    h1 = amp(1)
    hs = np.sqrt(sum(amp(k) ** 2 for k in range(2, nh + 1)))
    return float(100 * hs / h1)


def ptp(tt, x, t0=6e-3):
    m = tt >= t0
    return float(x[m].max() - x[m].min())


cases = [(0.3, "single-coil"), (2.0, "hot humbucker"), (5.0, "upstream boost")]
tran_res, tran_waves = {}, {}
for vpp, label in cases:
    tag = f"tr_{str(vpp).replace('.', 'p')}"
    tt, sig = tran(vpp, tag)
    tran_waves[vpp] = (tt, sig)
    tran_res[f"{vpp}Vpp"] = {
        "label": label,
        "input_Vpp": round(ptp(tt, sig["gsrc"]), 4),
        "ES8388_LIN1_Vpp": round(ptp(tt, sig["lin1"]), 4),
        "LIN1_pct_of_FS": round(100 * ptp(tt, sig["lin1"]) / FS_VPP, 1),
        "output_jack_Vpp": round(ptp(tt, sig["jout"]), 4),
        "output_gain_dB": round(20 * np.log10(ptp(tt, sig["jout"]) / ptp(tt, sig["gsrc"])), 3),
        "THD_LIN1_pct": round(thd_pct(tt, sig["lin1"]), 4),
        "THD_out_pct": round(thd_pct(tt, sig["jout"]), 4),
        "opamp_peak_V": {n: [round(float(sig[n][tt >= 6e-3].min()), 3), round(float(sig[n][tt >= 6e-3].max()), 3)]
                         for n in ["buf", "lpf_o", "rec_o"]},
    }

# max unclipped input: THD at LIN1 or output exceeding 1 %, or LIN1 reaching FS
def metrics(vpp):
    tt, sig = tran(vpp, "tr_sweep")
    return (thd_pct(tt, sig["lin1"]), thd_pct(tt, sig["jout"]), ptp(tt, sig["lin1"]),
            ptp(tt, sig["jout"]) / ptp(tt, sig["gsrc"]))

sweep = []
for vpp in np.arange(1.0, 16.01, 0.5):
    th_in, th_out, lin_pp, g = metrics(float(vpp))
    sweep.append((float(vpp), th_in, th_out, lin_pp, g))
    if max(th_in, th_out) > 1.0:
        break

def bad(m):
    return max(m[0], m[1]) > 1.0

lo = sweep[-2][0] if len(sweep) > 1 else 0.5
hi = sweep[-1][0]
clipped_at_end = bad(sweep[-1][1:3])
thd_limit = None
if clipped_at_end:
    for _ in range(14):
        mid = 0.5 * (lo + hi)
        if bad(metrics(mid)[:2]):
            hi = mid
        else:
            lo = mid
    thd_limit = lo

# ADC full-scale limit: LIN1 Vpp == FS_VPP (use small-signal gain LIN1/in)
g_adc = ptp(*[tran_waves[0.3][0], tran_waves[0.3][1]["lin1"]]) / 0.3
adc_limit = FS_VPP / g_adc
cands = [x for x in [thd_limit, adc_limit] if x is not None]
max_unclipped = min(cands)
limiting = "ES8388 ADC full scale (2.83 Vpp)" if adc_limit == max_unclipped else "analog clipping (THD > 1 %)"

head = {
    "cases": tran_res,
    "sweep": [{"input_Vpp": s[0], "THD_LIN1_pct": round(s[1], 4), "THD_out_pct": round(s[2], 4),
               "LIN1_Vpp": round(s[3], 4), "gain": round(s[4], 4)} for s in sweep],
    "LIN1_over_input_small_signal": round(g_adc, 4),
    "input_Vpp_at_ADC_full_scale": round(adc_limit, 3),
    "input_Vpp_at_THD_1pct": round(thd_limit, 3) if thd_limit else None,
    "max_unclipped_input_Vpp": round(max_unclipped, 3),
    "limited_by": limiting,
}

summary = {"netlist": NET, "C8": "820p", "ac": ac, "input_impedance": zin_ac, "transient": head}
json.dump(summary, open(os.path.join(HERE, "afe_results.json"), "w"), indent=2)

# ------------------------------------------------------------------ plots
plt.rcParams.update({"font.size": 10, "axes.titlesize": 12, "axes.labelsize": 11,
                     "legend.fontsize": 9, "figure.dpi": 100})

fig, ax = plt.subplots(figsize=(10, 6))
ax.semilogx(f, loop_db, lw=2.2, color="#1f4e9c", label="Full loop: V(out jack) / V(in)")
ax.semilogx(f, instage_db, lw=1.8, color="#d97706", label="Input stage: V(ES8388 LIN1) / V(in jack)")
ax.semilogx(f, outstage_db, lw=1.8, color="#15803d", label="Output stage: V(out jack) / V(DAC out)")
ax.axvspan(20, 20000, color="#9ca3af", alpha=0.12, label="Guitar band 20 Hz - 20 kHz")
for fx in [20, 1000, 18000]:
    ax.plot(fx, interp_db(f, loop_db, fx), "o", color="#1f4e9c", ms=4)
fc_loop = ac["full_loop_v_out_over_v_in"]["high_-3dB_Hz"]
ax.annotate(f"1 kHz loop gain {ref_loop:+.3f} dB", xy=(1000, ref_loop), xytext=(250, ref_loop - 6),
            arrowprops=dict(arrowstyle="->", color="#333"), fontsize=9)
ax.annotate(f"Loop -3 dB: {fc_loop/1e3:.1f} kHz", xy=(fc_loop, ref_loop - 3), xytext=(fc_loop * 1.15, ref_loop - 12),
            arrowprops=dict(arrowstyle="->", color="#333"), fontsize=9)
ax.annotate(f"18 kHz: {interp_db(f, loop_db, 18000) - ref_loop:+.2f} dB", xy=(18000, interp_db(f, loop_db, 18000)),
            xytext=(3000, ref_loop - 12), arrowprops=dict(arrowstyle="->", color="#333"), fontsize=9)
ax.set_xlim(5, 200e3)
ax.set_ylim(-50, 12)
ax.set_xlabel("Frequency (Hz)")
ax.set_ylabel("Gain (dB)")
ax.set_title("esp-pedal Analog Front-End - Frequency Response (ngspice, TL07xH model, 9 V analog)")
ax.grid(True, which="both", ls=":", alpha=0.6)
ax.legend(loc="lower left", framealpha=0.95)
fig.tight_layout()
fig.savefig(os.path.join(MEDIA, "afe_frequency_response.png"), dpi=300)
plt.close(fig)

fig, axs = plt.subplots(1, 3, figsize=(15, 5.2), sharey=True)
for ax, (vpp, label) in zip(axs, cases):
    tt, sig = tran_waves[vpp]
    m = (tt >= 8e-3) & (tt <= 11e-3)
    tms = (tt[m] - 8e-3) * 1e3
    ax.plot(tms, sig["gsrc"][m], color="#374151", lw=1.6, label="Input (guitar)")
    ax.plot(tms, sig["lin1"][m] - 1.65, color="#d97706", lw=1.6, label="ES8388 LIN1 (rel. 1.65 V)")
    ax.plot(tms, sig["jout"][m], color="#1f4e9c", lw=1.6, ls="--", label="Output jack")
    r = tran_res[f"{vpp}Vpp"]
    ax.axhline(FS_VPP / 2, color="#b91c1c", lw=1, ls=":")
    ax.axhline(-FS_VPP / 2, color="#b91c1c", lw=1, ls=":", label="ES8388 full scale (+/-1.41 V)")
    ax.set_title(f"{vpp} Vpp - {label}\nLIN1 {r['ES8388_LIN1_Vpp']:.2f} Vpp ({r['LIN1_pct_of_FS']:.0f} % FS), "
                 f"THD out {r['THD_out_pct']:.3f} %", fontsize=10.5)
    ax.set_xlabel("Time (ms)")
    ax.grid(True, ls=":", alpha=0.6)
axs[0].set_ylabel("Voltage (V)")
lim = max(3.0, 5.0 / 2 * 1.15)
axs[0].set_ylim(-lim, lim)
h, l = axs[0].get_legend_handles_labels()
fig.legend(h, l, loc="lower center", ncol=4, frameon=False, bbox_to_anchor=(0.5, -0.01))
fig.suptitle(f"esp-pedal Analog Front-End - 1 kHz Headroom (max unclipped input ~{max_unclipped:.2f} Vpp, "
             f"limited by {limiting})", fontsize=12)
fig.tight_layout(rect=(0, 0.05, 1, 0.95))
fig.savefig(os.path.join(MEDIA, "afe_headroom_transient.png"), dpi=300)
plt.close(fig)

fig, ax = plt.subplots(figsize=(10, 6))
mz = (f >= 5) & (f <= 200e3)
ax.loglog(f[mz], zin[mz] / 1e6, lw=2.2, color="#1f4e9c", label="|Z_in| = |V(in jack) / I(source)|")
ax.axhspan(0.9, 1.0, color="#15803d", alpha=0.12, label="Target 0.9 - 1.0 MOhm")
ax.axvspan(20, 20000, color="#9ca3af", alpha=0.12, label="Guitar band 20 Hz - 20 kHz")
z1k = zin_ac["1000Hz_ohm"] / 1e6
ax.annotate(f"1 kHz: {z1k:.3f} MOhm", xy=(1000, z1k), xytext=(1500, 0.55),
            arrowprops=dict(arrowstyle="->", color="#333"), fontsize=9)
ax.set_xlim(5, 200e3)
ax.set_xlabel("Frequency (Hz)")
ax.set_ylabel("Input impedance |Z_in| (MOhm)")
ax.set_title("esp-pedal Analog Front-End - Input Impedance vs Frequency (effect path, ngspice)")
ax.grid(True, which="both", ls=":", alpha=0.6)
ax.legend(loc="lower left", framealpha=0.95)
fig.tight_layout()
fig.savefig(os.path.join(MEDIA, "afe_input_impedance.png"), dpi=300)
plt.close(fig)

print(json.dumps(summary, indent=2))
