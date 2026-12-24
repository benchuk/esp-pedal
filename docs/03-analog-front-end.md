# esp-pedal — Step 3: Analog Front-End, Output Conditioning and True Bypass

Status: **Simulated (ngspice 44.2, TI TL07xH macromodel, 9.0 V analog rail)** — not yet built or measured on the bench.
Builds on [01-architecture.md](01-architecture.md) (rev B: 9 V DC center-negative pedalboard power + LiPo, 3 stompbox switches, DPDT latching-relay true bypass).

Files:
- SPICE netlist: [`hardware/spice/afe_complete.cir`](../hardware/spice/afe_complete.cir) (+ TI model `hardware/spice/models/tl07xh_ng.lib`)
- Simulation/plot driver: [`hardware/spice/run_sim_and_plot.py`](../hardware/spice/run_sim_and_plot.py) → writes [`hardware/spice/afe_results.json`](../hardware/spice/afe_results.json)
- Plots: [`media/afe_frequency_response.png`](../media/afe_frequency_response.png), [`media/afe_headroom_transient.png`](../media/afe_headroom_transient.png), [`media/afe_input_impedance.png`](../media/afe_input_impedance.png)

Reproduce:
```bash
cd hardware/spice
ngspice -b -D ngbehavior=psa afe_complete.cir   # parses cleanly
python3 run_sim_and_plot.py                    # AC, transient/headroom, Zin + 3 PNGs + JSON
```

## 1. Design goals

| Goal | Target |
|---|---|
| Analog supply | 9.0 V analog (9V_A), +4.5 V VREF |
| Input impedance (effect path) | ~1 MΩ (0.9–1.0 MΩ), guitar-friendly Hi-Z |
| Loop gain, input jack → output jack | 0 dB (unity), so the pedal is level-neutral in a chain |
| Passband flatness 20 Hz – 18 kHz | within ±0.5 dB |
| Anti-alias / reconstruction filtering | ≥ 2nd order LPF, corner ≈ 30 kHz; attenuation toward 48 kHz sample images |
| Headroom | clean with 0.3 Vpp (single-coil), 2 Vpp (hot humbucker) and 5 Vpp (boost/overdrive upstream) |
| Codec protection | ES8388 LIN1 never sees more than 3V3_A + diode drop; FS = 1.0 Vrms = 2.83 Vpp |
| Bypass | true bypass through DPDT latching relay, no pop when switching |

## 2. Signal chain

```mermaid
flowchart LR
  IN[1/4in TS IN] --> K1A[K1 pole 1<br/>HFD4/5-LSR]
  K1A -- effect --> BUF[U1A Hi-Z buffer<br/>1 MΩ pulldown, RF filter]
  BUF --> AALPF[U1B Sallen-Key LPF<br/>Butterworth ~31 kHz]
  AALPF --> ATT[Attenuator R6/R7<br/>~0.47x incl. 20 kΩ codec Zin]
  ATT --> ADC[ES8388 LIN1 ADC<br/>bias 1.65 V]
  ADC --> DSP[ESP32-S3 DSP<br/>effect apps]
  DSP --> DAC[ES8388 LOUT1 DAC]
  DAC --> REC[U1C reconstruction LPF<br/>~30 kHz + makeup gain 2.11x]
  REC --> OUTC[DC block C9 + 270 Ω build-out]
  OUTC --> K1B[K1 pole 2]
  K1B --> OUT[1/4in TS OUT]
  K1A -. true bypass .-> K1B
```

### 2.1 Schematic detail (values exactly as in `afe_complete.cir`)

```
GUITAR SOURCE (model)          VG -- RSRC 10 Ω -- jin

K1 pole 1 (effect position)    jin -- RK1A 0.05 Ω -- eff_in

U1A  Hi-Z INPUT BUFFER
   eff_in -- R1 1 MΩ -- GND                     (input pulldown / pickup DC return)
   eff_in -- C1 100 nF -- c_in                  (AC coupling)
   c_in   -- R2 10 MΩ -- VREF (+4.5 V)          (bias; 10 MΩ keeps Zin high)
   c_in   -- R3 2.2 kΩ -- inp                   (RF stopper)
   inp    -- C2 100 pF -- GND                   (RF shunt)
   inp    -- D1A (BAV99) -> v9a ; GND -- D1B (BAV99) -> inp     (input clamps)
   U1A: + = inp, output tied to - = buf          (unity-gain follower)

U1B  ANTI-ALIAS LPF (Sallen-Key, 2nd-order Butterworth)
   buf -- R4 3.3 kΩ -- sk_a -- R5 3.3 kΩ -- sk_b
   sk_a -- C3 2.2 nF (C0G) -- lpf_o
   sk_b -- C4 1.1 nF (C0G) -- VREF
   U1B: + = sk_b, output = - = lpf_o             (unity gain)

ATTENUATOR + CODEC INPUT PROTECTION
   lpf_o -- R6 4.22 kΩ -- att -- R7 4.7 kΩ -- VREF
   att   -- C5 10 µF -- adc_s -- R8 100 Ω -- lin1
   lin1  -- D2A (BAV99) -> 3V3_A ; GND -- D2B (BAV99) -> lin1   (codec clamps)
   lin1  -- RADC 20 kΩ -- cmid (1.65 V)          (ES8388 LIN1 Zin, biased at AVDD/2)

ES8388  ADC -> DSP (unity) -> DAC   (modelled as 1:1 passthrough)
   ECODEC: lout_i = lin1 - cmid ; lout_i -- RCODEC 10 Ω -- lout1   (DAC Rout, assumption)

U1C  RECONSTRUCTION LPF (~30 kHz) WITH MAKEUP GAIN
   lout1 -- C6 10 µF -- oc_in -- R9 100 kΩ -- VREF
   oc_in -- R10 2.7 kΩ -- oc_a -- R11 8.2 kΩ -- oc_b
   oc_a  -- C7 1.2 nF (C0G) -- rec_o
   oc_b  -- C8 820 pF (C0G) -- VREF
   U1C: + = oc_b, - = oc_fb ; rec_o -- RF 5.23 kΩ -- oc_fb -- RG 4.7 kΩ -- VREF
        gain K = 1 + 5.23k/4.7k = 2.113

OUTPUT CONDITIONING
   rec_o -- C9 10 µF -- ob -- R14 270 Ω -- outb -- RK1B 0.05 Ω (K1 pole 2) -- jout
   outb  -- R15 100 kΩ -- GND                   (output pulldown)
   jout  -- RLOAD 1 MΩ -- GND                   (next pedal / amp input)

U1D  +4.5 V VREF
   v9a -- R16 10 kΩ -- vdiv -- R17 10 kΩ -- GND ; vdiv -- C10 47 µF -- GND
   U1D buffer -> vbuf -- R18 100 Ω -- VREF ; VREF -- C11 10 µF -- GND
```

The netlist models the **effect path** (relay in the effect position). In bypass, K1 pole 1 connects the IN jack tip directly to the OUT jack tip and pole 2 disconnects the effect output.

## 3. Gain staging and ES8388 protection

- **ES8388 full scale** (datasheet): full-scale input/output level = AVDD/3.3 Vrms. With 3V3_A = 3.3 V this is **1.0 Vrms = 2.828 Vpp**; LIN1 input impedance **20 kΩ**, internally biased at AVDD/2 = 1.65 V.
- **Input attenuation**: the divider R6 / (R7 ∥ 20 kΩ) plus R8 gives a measured LIN1/input ratio of **0.4719** at 1 kHz (−6.52 dB). A 5.99 Vpp guitar-side signal therefore reaches the 2.83 Vpp ADC full scale.
- **Makeup gain**: U1C has K = 1 + RF/RG = 1 + 5.23 kΩ / 4.7 kΩ = **2.113** (+6.50 dB). Together with the codec and output loading this restores the loop to **−0.055 dB at 1 kHz** (unity within 0.6 %).
- **Level budget (simulated, 1 kHz):**

| Input | LIN1 level | % of ADC FS | Output jack | THD at output |
|---|---:|---:|---:|---:|
| 0.3 Vpp (single-coil) | 0.142 Vpp | 5.0 % | 0.298 Vpp | 0.002 % |
| 2.0 Vpp (hot humbucker) | 0.944 Vpp | 33.4 % | 1.988 Vpp | 0.003 % |
| 5.0 Vpp (upstream boost) | 2.360 Vpp | 83.4 % | 4.969 Vpp | 0.002 % |

- **Maximum unclipped input:** the ES8388 ADC reaches full scale at **5.99 Vpp** input. The analog stages clip later: output THD passes 1 % at **7.22 Vpp** input (op-amp swing on the 9 V rail, around 0.6–8.4 V). So the usable clean input range is **≈ 6.0 Vpp**, limited by the ADC, which leaves headroom above a 5 Vpp boosted signal.
- **Protection:** D1 (BAV99) clamps the op-amp input to 0…9 V for cable discharge/static; R3 2.2 kΩ limits clamp current. D2 (BAV99) clamps LIN1 to GND…3V3_A, with R8 100 Ω limiting the current if the guitar side swings far beyond normal levels. C5 re-references the signal from VREF 4.5 V to the codec's 1.65 V bias.

## 4. Simulation results (ngspice)

![Frequency response](../media/afe_frequency_response.png)

![Headroom](../media/afe_headroom_transient.png)

![Input impedance](../media/afe_input_impedance.png)

### 4.1 Targets vs measured

| Parameter | Target | ngspice result | Status |
|---|---|---|---|
| Loop gain at 1 kHz | 0 dB | **−0.055 dB** (0.9937×) | Pass |
| Loop at 20 Hz | within ±0.5 dB of 1 kHz | **−0.102 dB** (−0.047 dB rel.) | Pass |
| Loop at 82 Hz (low E) | within ±0.5 dB | **−0.088 dB** | Pass |
| Loop at 18 kHz | within ±0.5 dB | **+0.047 dB** (+0.102 dB rel.) | Pass |
| Loop flatness 20 Hz – 18 kHz | ≤ 0.5 dB | **0.30 dB** | Pass |
| Loop at 24 kHz | — | −0.904 dB | info |
| Loop at 48 kHz (sample rate) | attenuated | **−14.01 dB** | info |
| Loop −3 dB high corner | ≈ 30 kHz | **30.0 kHz** | Pass |
| Input stage (LIN1 / in) 1 kHz / −3 dB | — | −6.52 dB / 30.9 kHz | info |
| Output stage (out / DAC) 1 kHz / −3 dB | — | +6.47 dB / 40.2 kHz (slight HF lift compensates input-stage droop) | info |
| Low-frequency −3 dB | < 20 Hz | below 5 Hz sweep start | Pass |
| Headroom, 5 Vpp input | clean | LIN1 83 % FS, THD 0.002 % | Pass |
| Max unclipped input | > 5 Vpp | **5.99 Vpp** (ADC full scale) | Pass |
| \|Z_in\| at 20 Hz / 82 Hz | 0.9–1.0 MΩ | **0.911 MΩ / 0.909 MΩ** | Pass |
| \|Z_in\| at 1 kHz | 0.9–1.0 MΩ | **0.783 MΩ** | Below target |
| \|Z_in\| at 5 / 10 / 20 kHz | 0.9–1.0 MΩ | 0.292 / 0.152 / **0.077 MΩ** | Below target |

### 4.2 Input impedance — open issue

The resistive part is right: R1 1 MΩ ∥ R2 10 MΩ ≈ 0.909 MΩ, confirmed at 20–82 Hz. Above a few hundred hertz \|Z_in\| falls because of roughly **100 pF** of shunt capacitance. That matches **C2 (100 pF RF shunt)**, which loads the input through C1. A guitar pickup's own inductance and the cable capacitance interact with the pedal's input impedance, so this roll-off can move the pickup resonance and slightly dull the top end compared with a 1 MΩ resistive load.

Not changed in this step (the netlist was kept as designed). Candidate fixes to evaluate next: reduce C2 (e.g. 22–47 pF) or move the RF shunt behind more series resistance, then re-run `run_sim_and_plot.py`. To be decided together with the bench measurement.

## 5. True bypass relay and anti-pop

- **Relay:** Hongfa **HFD4/5-LSR**, LCSC **C5298146** — SMD DPDT, 5 V **single-coil latching**. It holds its state with no power, so the pedal passes signal in bypass even when unpowered. Through-hole alternative: HFD2/005-M-L2 (C399485).
- **Drive:** a single-coil latching relay needs polarity reversal, so it is driven by an H-bridge on 2 GPIOs with a ~30 ms pulse from the 5 V rail (see architecture §6.2). The center momentary footswitch (`FS_BYPASS`, GPIO9) toggles effect ↔ bypass; the two side switches are digital controls exposed to apps.
- **Wiring:** pole 1 — IN jack tip to either the effect input (U1A) or the OUT jack tip; pole 2 — effect output (outb) to the OUT jack tip in effect mode, disconnected in bypass.
- **Anti-pop sequence (~10 ms mute window):**
  1. Soft-mute the ES8388 DAC (mute register) and/or fade the DSP output over ~5 ms.
  2. Pulse the relay coil (~30 ms).
  3. Wait ~10 ms for contact bounce to settle.
  4. Unmute / fade in over ~5–10 ms.
- **DC levels:** R1 (1 MΩ to GND) at the input and R15 (100 kΩ to GND) at the output keep both sides of the relay contacts at 0 V DC, so the contacts switch at equal potential and there is no DC step (pop). R14 270 Ω isolates the output stage from cable capacitance.
- On boot, firmware forces the relay to **bypass**.

## 6. Analog BOM (effect path)

| Ref | Value / part | Notes | LCSC |
|---|---|---|---|
| U1 | **TL074HIDR** (quad, U1A–U1D) | JFET-input, low noise, 9 V supply | **C2878713** |
| D1, D2 | **BAV99** (dual series diode) | input and codec clamps | **C2500** |
| K1 | **HFD4/5-LSR** | DPDT latching true-bypass relay | **C5298146** |
| R1–R18, RF, RG | 1 MΩ, 10 MΩ, 2.2 kΩ, 3.3 kΩ, 4.22 kΩ, 4.7 kΩ, 100 Ω, 2.7 kΩ, 8.2 kΩ, 5.23 kΩ, 100 kΩ, 270 Ω, 10 kΩ, 100 Ω | standard JLCPCB Basic 0603 1 % resistors | Basic parts |
| C2, C3, C4, C7, C8 | 100 pF, 2.2 nF, 1.1 nF, 1.2 nF, 820 pF | C0G/NP0 filter capacitors | — |
| C1 | 100 nF | input AC coupling (film or C0G/X7R) | — |
| C5, C6, C9, C10, C11 | 10 µF, 10 µF, 10 µF, 47 µF, 10 µF | electrolytic/film AC-coupling and VREF decoupling | — |

Rough analog BOM cost: **≈ $0.90 excluding the relay** (relay ≈ $1.43). Resistor/capacitor LCSC numbers to be assigned during schematic capture.

## 7. Bench verification checklist

1. **Supplies:** 9V_A = 9.0 V ± 0.1 V; VREF = 4.5 V ± 0.05 V; 3V3_A = 3.3 V.
2. **DC levels:** buf, lpf_o, rec_o ≈ 4.5 V; lin1 ≈ 1.65 V; outb ≈ 0 V (no DC at the output jack).
3. **Unity gain:** 1 kHz, 1 Vpp sine in → output jack within ±0.2 dB of input (effect on).
4. **Frequency response:** sweep 20 Hz – 20 kHz; deviation ≤ ±0.5 dB; −3 dB corner near 30 kHz.
5. **Input impedance:** measure with a series resistor method at 82 Hz, 1 kHz and 10 kHz; compare with the simulated 0.91 / 0.78 / 0.15 MΩ and decide on C2.
6. **Headroom:** raise a 1 kHz input until the output distorts; clipping/ADC full scale expected near 6 Vpp input; check 5 Vpp is clean.
7. **Noise:** input shorted, effect on; measure output noise (A-weighted) and check for switching/LED/Wi-Fi artifacts.
8. **True bypass:** bypass or unpowered → IN tip connected to OUT tip (continuity), no tone loss vs a straight cable.
9. **Pop:** toggle bypass repeatedly while listening/scoping the output; no audible pop, mute window ≈ 10 ms.
10. **Protection:** plug/unplug cables with amp on; no damage, no loud thumps.
