# 08 - esp-pedal Desktop Simulator (macOS / Linux)

Status: built and verified on the Linux box (57/57 automated checks pass) and compiled
on Ben's MacBook Pro M2 (Apple clang, arm64). Nothing was ordered or sent anywhere.

![Simulator UI](../media/mac_sim_ui_tuner_mode.png)

## 1. What it is

A self-contained desktop simulator of the esp-pedal. The **same portable C11 effect code**
that will run on the ESP32-S3 processes every audio block, and a browser UI that looks like
the compact retro-modern pedal shows the screen, knobs, LED bar, LED MODE button and footswitches.

```
                 firmware/mac_sim/
 WAV file  --->  libesp_pedal.dylib (.so)  --float32 PCM-->  local Python server  --HTTP-->  browser (Web Audio)
                 C11: 6 effects + meters                    127.0.0.1:8765                  stompbox UI + speakers
```

* No Homebrew, no pip packages, no npm. Needs only `clang` and `python3`, both provided by
  Apple's Xcode Command Line Tools (already installed on Ben's Mac).
* Audio playback uses the browser **Web Audio API** with an **AudioWorklet** (`web/pcm-player.js`).
  The page pulls processed PCM blocks (2048 samples = 42.7 ms) from the local server and keeps
  about 160 ms buffered, so knob, effect and bypass changes are heard within ~0.2 s.
  If AudioWorklet is unavailable the page falls back to ScriptProcessor.

## 2. Running it on the Mac

Double-click **`ESP-Pedal Simulator.command`** (or `run_mac_sim.command`) in Finder, or in Terminal:

```bash
cd ~/esp-pedal-simulator
./build_and_launch_mac.sh
```

The script runs `make`, starts the server and opens `http://127.0.0.1:8765/` in the default
browser (if the port is busy it uses the next free port and prints the URL). Stop it with Ctrl+C
in the Terminal window.

Run the automated tests: `./build_and_launch_mac.sh --test`
Command-line rendering: `./ep_sim_cli samples/guitar_riff_clean.wav out.wav 3 0.5 0.5 0.4`
(effect index 0..5, then the three pots 0..1, then optional bypass 0/1).

If macOS Gatekeeper blocks a downloaded `.command` file, right-click it and choose *Open*.

## 3. Using the UI

| Control | Action |
|---|---|
| Play / Stop | start or pause the loaded guitar track (Space = play/pause) |
| Load WAV… / drag & drop | any WAV: PCM 8/16/24/32-bit or float 32/64-bit, mono or multi-channel; other sample rates are resampled to 48 kHz |
| Sample menu | built-in synthesized guitar: `guitar_riff_clean.wav`, `guitar_chords.wav`, `guitar_tuning_notes.wav` (E2 A2 D3 G3 B3 E4) |
| 3 knobs | drag up/down or scroll; labels and values follow the active effect |
| ◀ PREV / NEXT ▶ | previous / next effect (Left / Right arrow keys) |
| TRUE BYPASS | bit-exact dry passthrough (B key); the small red LED is lit while the effect is on |
| LED MODE button | switches the 8-LED bar between LEVEL and TUNER (L key) |
| Export Processed WAV | downloads the whole track rendered with the current effect, knobs and bypass state |

The LCD shows the effect name and number, EFFECT ON / TRUE BYPASS, the dry input (orange) and
wet output (cyan) waveforms over a spectrum, the three pot values, the effect status line, and a
footer with the tuner and level readings.

The **Live Parallel Monitor** on the right always shows **both** meters: the pre-FX tuner
(note, Hz, cents needle) and the post-FX level (RMS and peak-hold dBFS, clip flag).

## 4. Signal flow and meters

```
 dry guitar in --+----------------------------> [ active effect | true bypass ] --+--> output
                 |                                                                 |
                 +--> TUNER (YIN, pre-FX, always running)                          +--> LEVEL (RMS/peak, post-FX)
                                   BTN_LED_MODE (SW3) selects which meter drives the 8 RGB LEDs
```

* **TUNER** (`firmware/meters/dsp_meters.c`) always analyses the **dry input before the effect**,
  whatever effect is active and also in true bypass. YIN on audio decimated by 6 (8 kHz),
  1024-sample window, updated every 512 samples. Reports note name, Hz and cents (-50..+50).
* **LEVEL** always analyses the **final output after the effect** (Ben: "the level should sample
  the output after the effects"), with ~150 ms RMS averaging and a peak follower (0.5 s release).
* **LED bar, LEVEL mode:** -48 dBFS .. 0 dBFS across 8 LEDs; LEDs 0-4 green, 5-6 yellow,
  LED 7 red; LED 7 latches red for 1 s after a peak >= -0.5 dBFS (clip).
* **LED bar, TUNER mode:** in tune (|cents| <= 3) the two centre LEDs are green; otherwise one LED
  shows the offset position (flat = left, sharp = right), green <= 3 cents, amber <= 12 cents, red beyond.

## 5. The six effects (portable C11, `esp_pedal_sdk.h`)

| # | Effect | File | POT 1 | POT 2 | POT 3 | Notes |
|---|---|---|---|---|---|---|
| 0 | Overdrive | `firmware/effects/fx_overdrive.c` (existing) | Drive | Tone | Level | mid-hump overdrive style, 4x oversampled asymmetric soft clip |
| 1 | Fuzz | `firmware/effects/fx_fuzz.c` | Fuzz | Tone | Level | 2-stage hard clip, 4x oversampled; screen params Bias, Gate, Silicon/Germanium |
| 2 | Octave Fuzz | `firmware/effects/fx_octave_fuzz.c` | Fuzz | Octave | Level | octave-up fuzz style full-wave rectifier octave-up blended with fuzz |
| 3 | Echo | `firmware/effects/fx_echo.c` | Time | Feedback | Mix | tape echo 60..1000 ms, wow + flutter + tape noise, HP/LP and saturation in feedback, tap tempo |
| 4 | Flanger | `firmware/effects/fx_flanger.c` | Rate | Depth | Feedback | 0.5..8 ms modulated delay, feedback -95..+95 %, sine/triangle, Manual |
| 5 | Optical Vibe | `firmware/effects/fx_optical_vibe.c` | Speed | Intensity | Mix | 4 all-pass stages at ~50/150/450/1300 Hz, asymmetric lamp/LDR LFO, Mix = chorus..vibrato |

All effects: no allocation inside `process_block` (buffers allocated in `init` through the host
allocator), denormals flushed, NaN/Inf inputs sanitised, outputs limited to +-1.
Each file exports `ep_effect_descriptor`; the simulator build compiles each with
`-Dep_effect_descriptor=ep_fx_<name>` so all six link into one library.

## 6. C ABI of the shared library (`src/ep_sim_api.h`)

`ep_sim_create`, `ep_sim_destroy`, `ep_sim_load_wav`, `ep_sim_load_samples`, `ep_sim_set_effect`,
`ep_sim_set_bypass`, `ep_sim_set_pot`, `ep_sim_set_led_mode` (-1 toggles), `ep_sim_set_playing`,
`ep_sim_set_loop`, `ep_sim_seek`, `ep_sim_set_input_gain_db`, `ep_sim_set_param`, `ep_sim_footswitch`,
`ep_sim_process_block`, `ep_sim_process_input`, `ep_sim_get_state` (64 floats), `ep_sim_get_scope`,
`ep_sim_get_spectrum`, `ep_sim_render`, `ep_sim_render_wav`, plus name/format helpers.
The library is thread-safe (internal mutex), built with `-O2 -shared/-dynamiclib -fPIC`.

## 7. Files

```
firmware/effects/fx_fuzz.c, fx_octave_fuzz.c, fx_echo.c, fx_flanger.c, fx_optical_vibe.c   new effects
firmware/meters/dsp_meters.c, dsp_meters.h                                           pre-FX tuner + post-FX level
firmware/mac_sim/
  src/ep_sim_engine.c, src/ep_sim_api.h     engine + C ABI
  src/ep_sim_cli.c                          CLI harness
  src/fx_overdrive.c, src/esp_pedal_sdk.h   copies of the original overdrive and SDK (originals untouched)
  Makefile                                  builds .dylib on macOS, .so on Linux, and ep_sim_cli
  esp_pedal_sim_server.py                   stdlib HTTP server + ctypes bridge
  web/index.html, style.css, app.js, pcm-player.js
  samples/*.wav                             built-in guitar signals (tools/make_guitar_samples.py)
  tests/test_engine.py                      automated tests
  tools/plot_overview.py                    media/sim_6_effects_overview.png
  build_and_launch_mac.sh, ESP-Pedal Simulator.command, run_mac_sim.command
```

## 8. Verification (Linux box, gcc, `-Wall -Wextra -Wpedantic -Wshadow -Werror`)

Full log: `firmware/mac_sim/tests/test_results.log`. Summary:

* All 6 effects render `guitar_riff_clean.wav` non-silent with 0 NaN/Inf; every pair of effects is
  distinct (waveform difference, spectral centroid or RMS).
* True bypass: output is bit-exact equal to the dry input for every selected effect
  (max difference 0), also in the exported WAV.
* Pre-FX tuner on `guitar_tuning_notes.wav`, measured with Overdrive active, Octave Fuzz active and
  in true bypass: worst error **+0.21 cents** (E4), all others within 0.1 cent, correct note names.
* Post-FX level: turning the Overdrive LEVEL pot changed the output by +19.79 dB and the meter RMS by
  +19.79 dB; the meter RMS matches the measured RMS of the actual output within 0.05 dB, so it
  follows the signal **after** the effects.
* LED colours and LED MODE toggling verified.

![6 effects overview](../media/sim_6_effects_overview.png)

## 9. Known limits / next steps

* The simulator plays files; live guitar input from a Mac audio interface is not wired yet
  (`ep_sim_process_input` already exists in the ABI for it).
* Browser audio latency is about 160-200 ms (buffering), fine for auditioning but not for playing live.
* Octave Fuzz keeps some fundamental together with the doubled octave (typical of rectifier octavers);
  voicing can be tuned by ear.
* Next: the 3D-printed enclosure.
