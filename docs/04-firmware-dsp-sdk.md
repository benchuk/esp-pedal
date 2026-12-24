# esp-pedal — Step 4: Firmware Architecture, Real-Time DSP Effect SDK & Mac Simulator

*Open-source, low-cost ESP32-S3 digital guitar effects pedal — design notes for the 2bitornot2bit.com blog and 2BitOrNot2Bit YouTube series.*

Status: **Step 4 prototype complete (desktop-verified).** The SDK header, three effect apps and the offline simulator compile with **zero warnings** and were run on this build box. The on-device firmware (ESP-IDF tasks, LVGL, `esp_elf` loading) is specified here but **not yet written or measured on hardware**; all CPU numbers below are desktop (x86-64) numbers unless stated otherwise.

Related: [01-architecture.md](01-architecture.md) (pin map, power, bypass) · [03-analog-front-end.md](03-analog-front-end.md) (analog path, anti-pop).

Files:

| Item | Path |
|---|---|
| SDK header | [`firmware/sdk/esp_pedal_sdk.h`](../firmware/sdk/esp_pedal_sdk.h) |
| Effects | [`firmware/effects/fx_overdrive.c`](../firmware/effects/fx_overdrive.c), [`fx_delay.c`](../firmware/effects/fx_delay.c), [`fx_tuner.c`](../firmware/effects/fx_tuner.c) |
| Simulator | [`firmware/sim/`](../firmware/sim/) (`sim_main.c`, `Makefile`, `verify_results.py`, `plot_results.py`, `mac_realtime_readme.md`) |
| Outputs | `firmware/sim/out/` (6 WAV files, CSV traces, logs) |
| Figure | [`media/dsp_sim_demo.png`](../media/dsp_sim_demo.png) |

---

## 1. Dual-core ESP32-S3 architecture

The ESP32-S3 has two Xtensa LX7 cores at 240 MHz. The audio path must never wait for the screen, Wi-Fi or flash, so the cores are split by deadline:

* **Core 1 — `audio_dsp_task`** (pinned, highest priority, no flash writes, no locks): I2S DMA → float conversion → active effect → float conversion → I2S DMA.
* **Core 0 — everything else**: LVGL touchscreen UI, Wi-Fi app store / HTTP server, USB-C sideloading, pot ADC + smoothing, footswitch debouncing and gesture detection, the bypass relay state machine, and the SK6812 LEDs via RMT.

Core 0 → Core 1 communication uses **lock-free single-producer/single-consumer (SPSC) queues**: pot values (smoothed, ~1 kHz), footswitch events, and effect-switch commands. Core 1 → Core 0 uses a second SPSC queue/triple buffer for LED frames and status telemetry. No mutex is ever taken on Core 1.

```mermaid
flowchart LR
  subgraph C0["Core 0 - UI, control, connectivity"]
    ADC["ADC1 pots GPIO1/2/4<br/>oversample + smoothing"]
    FS["Footswitches<br/>FS_BYPASS GPIO9<br/>FS_LEFT GPIO42<br/>FS_RIGHT GPIO47"]
    GEST["Debounce + gestures<br/>short / long / double / hold"]
    REL["Bypass state machine<br/>10 ms soft mute +<br/>latching relay GPIO40/41"]
    UI["LVGL 2.8in ILI9341 + FT6336"]
    NET["Wi-Fi app store / HTTP"]
    USB["USB-C MSC / CDC sideload"]
    LED["RMT -> 8x SK6812 GPIO39"]
  end
  subgraph C1["Core 1 - audio_dsp_task (highest priority)"]
    RX["I2S DMA RX<br/>24-bit -> float"]
    FX["Active effect<br/>process_block()"]
    TX["float -> 24-bit<br/>I2S DMA TX"]
    LEDU["update_leds() @ 50 Hz"]
  end
  CODEC["ES8388 codec<br/>48 kHz I2S"] --> RX --> FX --> TX --> CODEC
  ADC -- "SPSC queue: pots" --> FX
  FS --> GEST
  GEST -- "SPSC queue: FS_LEFT / FS_RIGHT events" --> FX
  GEST -- "center press" --> REL
  FX -- "LED frame + status" --> LED
  FX -- "status / telemetry" --> UI
  NET --> LOADER["effect manager<br/>load .epfx"] -- "switch command" --> FX
  USB --> LOADER
  LEDU --> LED
```

### 1.1 Block size and latency budget

| Item | 32-sample block | **64-sample block (default)** |
|---|---|---|
| Block duration at 48 kHz | 0.667 ms | **1.333 ms** |
| Input DMA buffering (one block) | 0.67 ms | 1.33 ms |
| Processing (runs while the next block is captured) | within block | within block |
| Output DMA buffering (one block) | 0.67 ms | 1.33 ms |
| ES8388 ADC + DAC group delay (digital filters, estimated ~20–30 samples total) | ~0.5 ms | ~0.5 ms |
| Analog anti-alias / reconstruction filters | < 0.05 ms | < 0.05 ms |
| **Estimated round-trip latency** | **~2.0 ms** | **~3.2–3.5 ms** |

Double buffering (ping-pong) means the CPU processes block *N* while DMA fills block *N+1* and plays block *N−1*, so the DSP has a full block period to finish. 64 samples is the default: ~3.3 ms is well below the ~5–10 ms where players usually start to notice delay, and it halves the per-block overhead compared with 32. The ES8388 group delay is an estimate from typical codec filter lengths and must be confirmed with a loopback measurement on the prototype.

I2S format: 48 kHz, 32-bit slots carrying 24-bit samples (MCLK GPIO15, BCLK GPIO16, WS GPIO17, DOUT GPIO18, DIN GPIO38). Conversion to float divides by 2^23, so ±1.0 = codec full scale.

### 1.2 Memory placement

| Memory | Use |
|---|---|
| Internal SRAM (`ep_alloc_internal`) | effect state, filter/biquad states, oversampling histories, tuner buffers (~29 KB for the tuner) |
| Octal PSRAM, 8 MB (`ep_alloc_psram`) | long delay lines and loopers — the 2.0 s delay uses 384 016 bytes |
| Flash | code, effect files in a LittleFS/FAT partition |

PSRAM is slower and shares the cache, so per-sample random access is avoided where possible; sequential delay-line access is fine. N8R8 (cost-reduced option) has the same 8 MB PSRAM.

### 1.3 Footswitches and bypass

* **Centre `FS_BYPASS` (GPIO9)** belongs to the OS: it toggles the latching relay (`HFD4/5-LSR`) with the ~10 ms anti-pop mute described in step 3. Apps are told via `ep_controls_t.bypassed`.
* **`FS_LEFT` (GPIO42) and `FS_RIGHT` (GPIO47)** are debounced on Core 0 and classified into `SHORT_PRESS`, `LONG_PRESS`, `DOUBLE_TAP`, `HOLD_START`, `HOLD_END`, then queued to the active effect. The OS may reserve gestures globally (e.g. double-tap both = preset menu); an effect only receives what the OS forwards.
* Proposed timing: debounce 5 ms, long/hold threshold 600 ms, double-tap window 300 ms. A short press is delayed by the double-tap window only if the effect uses `DOUBLE_TAP`; tap-tempo effects should receive presses immediately (no double-tap detection on that switch).

---

## 2. Loadable effect modules: why native C/ELF beats Lua for guitar DSP

Effects are apps. They can be **statically linked** into the firmware (the three built-in effects) or **loaded dynamically** as native ELF plugins with Espressif's official [`esp_elf`](https://components.espressif.com/components/espressif/elf_loader) loader, which supports the ESP32-S3. In both cases the effect exports the same `ep_effect_descriptor`.

| | **Native C → ELF (`esp_elf`)** | **WebAssembly (WASM3 interpreter)** | **Lua 5.4 (interpreter)** | **LuaJIT** |
|---|---|---|---|---|
| Execution | native LX7 code, can use PIE SIMD | interpreted bytecode | interpreted bytecode | JIT native code |
| Speed vs native C (typical, order of magnitude) | ~1× | ~5–20× slower | ~30–100× slower | ~1.5–4× slower |
| Per-sample 48 kHz DSP (biquads, reverb, oversampling) | yes | light effects only | no | maybe light effects |
| Real-time safety | same as static C | interpreter overhead varies | GC pauses, allocations | JIT compile pauses, GC |
| Memory overhead | tiny (~10–30 KB .epfx files) | runtime + module | runtime + GC heap | large runtime |
| ESP32-S3 support | official Espressif component | port exists | port exists | **no Xtensa JIT back end** |
| Good for | **audio effects** | portable light DSP | **UI, automation, MIDI/preset scripts, LED animations** | desktop only |

Conclusion: **effects are native C (ELF plugins)**; **Lua is kept as an option for non-audio scripting** (screen pages, preset sequencing, LED animations, parameter automation), where its speed is irrelevant and its safety/simplicity is a plus. The speed ratios above are typical published orders of magnitude, not measurements on this project; a benchmark on the real board is planned.

Plugins are untrusted code running with full CPU access, so the loader should only allow symbols from an explicit SDK export table, enforce memory limits, and run a block-time watchdog that bypasses/mutes an effect that overruns its budget. Loading happens only while audio is muted (effect change), never mid-block.

---

## 3. SDK API reference (`esp_pedal_sdk.h`)

Zero dependencies beyond `stdint.h`, `stddef.h`, `stdbool.h`; C11; identical on ESP-IDF and macOS/Linux. Effects must not allocate, block, lock or print inside `process_block`, `on_footswitch` or `update_leds`.

### 3.1 Constants

| Name | Value | Meaning |
|---|---|---|
| `EP_SDK_VERSION` | 1.0 | checked by the loader |
| `EP_EFFECT_MAGIC` | `0x45504658` ("EPFX") | descriptor sanity check |
| `EP_SAMPLE_RATE` | 48000 | Hz |
| `EP_BLOCK_SMALL` / `EP_BLOCK_DEFAULT` / `EP_BLOCK_MAX` | 32 / 64 / 64 | samples per block |
| `EP_NUM_POTS`, `EP_NUM_LEDS` | 3, 8 | |
| `EP_PI` | 3.14159… | `M_PI` is not ISO C11 |
| `EP_EFFECT_EXPORT_SYMBOL` | `"ep_effect_descriptor"` | symbol the loader looks up |

### 3.2 Types

* `ep_led_rgb_t { uint8_t r, g, b; }`
* `ep_fs_id_t`: `EP_FS_LEFT`, `EP_FS_RIGHT`.
* `ep_fs_event_t`: `EP_FS_SHORT_PRESS`, `EP_FS_LONG_PRESS`, `EP_FS_DOUBLE_TAP`, `EP_FS_HOLD_START`, `EP_FS_HOLD_END`.
* `ep_mem_kind_t`: `EP_ALLOC_INTERNAL`, `EP_ALLOC_PSRAM`.
* `ep_controls_t { float pot[3]; uint32_t block_index; bool bypassed; }` — pots are normalized 0.0…1.0 and already smoothed by the host.
* `ep_host_t { sdk_version, sample_rate, block_size, alloc(bytes, kind), release(ptr), log(msg) }` — services from the OS/simulator. Helpers `ep_alloc_psram(host, n)` and `ep_alloc_internal(host, n)` wrap `alloc`. Allocations are zero-initialized and only allowed in `init()`.
* `ep_param_desc_t` — extra touchscreen parameters: `EP_PARAM_TOGGLE`, `EP_PARAM_ENUM`, `EP_PARAM_RANGE`.
* `ep_pot_fmt_t` — display hint: percent, dB, Hz, ms, or custom (`format_pot`).
* `ep_status_t { text[48], note[8], cents, frequency_hz, bpm, level_db }` — telemetry for the screen.

### 3.3 Descriptor `ep_effect_t`

| Field | Purpose |
|---|---|
| `magic`, `sdk_version` | validation |
| `id`, `name`, `author`, `version`, `category` | UI / store metadata |
| `pot_names[3]`, `pot_fmt[3]` | dynamic pot mapping shown on screen |
| `fs_left_label`, `fs_right_label` | default labels for the side footswitches |
| `params`, `param_count` | extra toggles/enums |
| `init(host)` / `deinit(state)` | create/destroy instance state |
| `process_block(state, in, out, n, ctl)` | real-time audio, n = 32 or 64, in/out may alias |
| `on_footswitch(state, fs, event)` | side footswitch events |
| `update_leds(state, leds[8])` | called at 30–60 Hz |
| `get_status_text(state, ep_status_t*)` | optional status/telemetry |
| `format_pot(state, pot, value, buf, len)` | optional custom pot text |
| `get_param` / `set_param` | optional UI parameter access |

Each effect defines `const ep_effect_t ep_effect_descriptor = { ... };`.

---

## 4. The three effect apps

### 4.1 Overdrive — `fx_overdrive.c`
mid-hump overdrive inspired. Input high-pass at 72 Hz → **4× oversampled** asymmetric soft clipper (`tanh(x + 0.15) − tanh(0.15)`, 31-tap windowed-sinc anti-alias filters) → DC blocker → tone (1-pole low-pass 700 Hz…6 kHz, log) → optional bright lift above 1.5 kHz → level (−60…+6 dB). Oversampling stops clipping harmonics from aliasing.

| Control | Mapping |
|---|---|
| Pot 1 **Drive** | pre-gain 1×…50× (squared pot law) |
| Pot 2 **Tone** | low-pass 700 Hz…6 kHz |
| Pot 3 **Level** | −60…+6 dB |
| `FS_LEFT` short | toggle **High-Gain Boost** (gain ×3); long = reset |
| `FS_RIGHT` short | toggle **Bright** |
| LEDs | input VU: LEDs 1–4 green, 5–6 yellow, 7 orange; LED 8 red = clip; LED 1 gets a blue tint while Boost is on |
| UI params | Boost, Bright toggles |

### 4.2 Tape delay — `fx_delay.c`
Delay line up to 2.0 s in PSRAM (384 KB), linear interpolation, feedback path with 4.5 kHz low-pass and gentle saturation, delay-time changes slewed (~50 ms) for tape-style pitch glide. Dry/wet uses an equal-power mix.

| Control | Mapping |
|---|---|
| Pot 1 **Time** | 20…2000 ms (log), overridden by tap tempo |
| Pot 2 **Feedback** | 0…0.95 |
| Pot 3 **Mix** | equal-power dry/wet |
| `FS_RIGHT` short | **Tap Tempo**, moving average of the last 3 intervals (50–2000 ms); long = clear tap, back to pot |
| `FS_LEFT` short | toggle **Freeze** (feedback 1, input muted); hold = momentary freeze |
| LEDs | LEDs 1–7: feedback level in blue, flashing white-blue on each beat; LED 8 cyan = freeze |
| Status | delay ms, BPM, "(tap)", "FREEZE" |

### 4.3 Chromatic tuner — `fx_tuner.c`
**YIN** pitch detection. Audio is low-passed (2-pole, 1.2 kHz) and decimated by 6 to 8 kHz; a 1024-sample window (~128 ms) is analysed every 512 input samples (~10.7 ms). Range ≈ 53 Hz…1.3 kHz. Parabolic interpolation on the difference-function minimum gives sub-sample lag; results are smoothed and the note/cents are computed against the reference A4.

| Control | Mapping |
|---|---|
| Pot 1 **Output** | 0 = mute while tuning … 1 = passthrough |
| Pot 2 **Reference** | A4 = 432…448 Hz |
| Pot 3 **LED Bright** | LED brightness |
| LEDs | within ±3 cents: LEDs 4+5 green; flat: red LEDs growing left from centre; sharp: blue LEDs growing right; 1…4 LEDs depending on error; dim white when no pitch |
| Status | note name (e.g. `A2`), cents, frequency |

---

## 5. Effect packaging and sideloading

**`.epfx` package** = ZIP container:

```
delay.epfx
├── manifest.json     id, name, author, version, category, sdk_version, min_firmware, sha256 of effect.elf
├── effect.elf        relocatable Xtensa ELF exporting ep_effect_descriptor
└── icon.png          optional, for the store / screen
```

Workflow:

1. **Wi-Fi app store:** the pedal joins Wi-Fi (or opens an AP + HTTP page). The store list is fetched, the user picks an effect on the touchscreen, the pedal downloads the `.epfx`, checks SHA-256, SDK version and the descriptor magic, and stores it in the effects partition.
2. **USB-C sideloading:** the pedal exposes a USB mass-storage drive (or a CDC serial upload command). Ben copies `.epfx` files from the Mac; on eject the firmware scans, validates and installs them.
3. **Activation:** audio is soft-muted, the old effect's `deinit` runs, the new effect is loaded (`esp_elf`) and `init` is called, then audio fades back in. The pot mapping, footswitch labels and LED behaviour change with the effect.

---

## 6. Mac / desktop simulator

`firmware/sim/sim_main.c` includes the three effect sources (renaming each `ep_effect_descriptor`), supplies the host allocator (tracking internal vs PSRAM bytes), synthesizes plucked guitar notes, injects footswitch events on a timeline, and records audio, LED frames (50 Hz) and status.

```bash
cd firmware/sim
make            # cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Wshadow
./sim_main
python3 verify_results.py
python3 plot_results.py
```

Live CoreAudio playback and an SDL2 pedal mock-up on macOS are described in [`mac_realtime_readme.md`](../firmware/sim/mac_realtime_readme.md) (design notes; not built yet).

### 6.1 Test signals
Synthesized plucked strings: harmonic series with 1/k^1.3 amplitudes, slight inharmonicity, faster decay of higher harmonics, 3 ms attack and a short pick-noise transient.
* Overdrive: E2 (82.41 Hz) + A2 (110 Hz) + E4 (329.63 Hz) strum at 0.05 s and again at 1.60 s; `FS_LEFT` (Boost) at 1.60 s, `FS_RIGHT` (Bright) at 2.60 s. Input peak 0.35.
* Delay: short plucks at 0.05, 0.35 and 2.30 s; taps on `FS_RIGHT` at 1.00, 1.50, 2.00, 2.50 s (500 ms = 120 BPM); Freeze on at 3.20 s, off at 4.10 s.
* Tuner: A2 110.00 Hz, A2 +30 cents, A2 −20 cents, E2, E4, then silence; output muted (pot 1 = 0).

### 6.2 Results (real run, gcc 14.2 `-O2`, x86-64 Linux box)

Build: `cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Wshadow -Werror` → **0 warnings, 0 errors**.

| Effect | Blocks | Avg / block | Median | p99 | Max | Avg of 1.333 ms budget | NaN / Inf / denormal outputs | Memory |
|---|---|---|---|---|---|---|---|---|
| Overdrive | 2250 | 10.6 µs | 10.5 µs | 16.6 µs | 24.4 µs | 0.79 % | 0 / 0 / 0 | 456 B internal |
| Delay | 3375 | 1.4 µs | 1.5 µs | 1.6 µs | 14.7 µs | 0.11 % | 0 / 0 / 0 | 112 B internal + 384 016 B PSRAM |
| Tuner | 3750 | 6.7 µs | 0.66 µs | 50.2 µs | 72.0 µs | 0.50 % | 0 / 0 / 0 | 29 384 B internal |

The tuner median is low because YIN runs only every 8th block; the p99/max values are the analysis blocks. These are **desktop** timings on a fast x86-64 CPU. The ESP32-S3 at 240 MHz (LX7 with a single-precision FPU) will be substantially slower; a factor of ~10–30× is a reasonable expectation, which would still leave the heaviest effect well inside the 1.33 ms budget, but this **must be measured on the board**.

**Overdrive.** Crest factor (peak/RMS) drops from 4.85 (dry) to 1.80 (wet), i.e. strong compression/sustain. Relative to 0–1 kHz, energy at 1–3 kHz rises from −27.5 dB (dry) to −18.1 dB (wet), and at 3–8 kHz from −46.8 dB to −38.7 dB: the added harmonics. Boost raises wet RMS 0.362 → 0.390; Bright raises the peak to full scale (1.000). The transfer curve is asymmetric (tube-like) as shown in panel 1b.

**Delay.** Before tapping, the Time pot (0.50) gives 200 ms, visible as repeats. After four taps 500 ms apart the status reads `500 ms 120.0 BPM (tap)`; the pluck at 2.309 s is followed by its echo at 2.808 s (**499 ms**). During Freeze the repeats at 3.308 s and 3.808 s have the same envelope peak (0.094 vs 0.092), i.e. the loop is held without decay; LED 8 turns cyan.

**Tuner (YIN).** Median over the steady part of each note:

| Note | True freq. | Detected | Reported note | Cents | Error |
|---|---|---|---|---|---|
| A2 in tune | 110.000 Hz | 110.037 Hz | A2 | +0.59 | +0.59 cents |
| A2 +30 cents | 111.923 Hz | 111.971 Hz | A2 | +30.74 | +0.74 cents |
| A2 −20 cents | 108.737 Hz | 108.781 Hz | A2 | −19.29 | +0.71 cents |
| E2 | 82.407 Hz | 82.448 Hz | E2 | +0.87 | +0.87 cents |
| E4 | 329.628 Hz | 329.727 Hz | E4 | +0.52 | +0.52 cents |

All errors are below 1 cent, with a small consistent sharp bias (~+0.6 cent) that can be calibrated out later. LED bar: A2 in tune → LEDs 4+5 green; +30 cents → LEDs 5–7 blue; −20 cents → LEDs 3–4 red; E4 in tune → LEDs 4+5 green.

![DSP simulator demo](../media/dsp_sim_demo.png)

WAV files in `firmware/sim/out/`: `overdrive_dry.wav`, `overdrive_wet.wav`, `delay_dry.wav`, `delay_wet.wav`, `tuner_input.wav`, `tuner_output_muted.wav` (48 kHz mono 16-bit).

---

## 7. Open items / next steps
* Write the ESP-IDF firmware skeleton: I2S DMA driver for ES8388, `audio_dsp_task` on Core 1, SPSC queues, footswitch gesture detector, relay state machine.
* Measure on-target CPU load per block and real round-trip latency (loopback).
* Integrate `esp_elf`, define the `.epfx` validator and the symbol export table.
* Build the live Mac front end (miniaudio / SDL2).
* Tune the overdrive voicing by ear against a reference mid-hump overdrive pedal; calibrate the tuner bias.
