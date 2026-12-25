---
name: esp-pedal-effect
description: Build, register, visualize, and verify a new real-time C11 guitar/voice DSP effect app for the esp-pedal open-source ESP32-S3 multi-effects pedal and its native SDL2 simulator. Use when adding a new effect, porting a DSP algorithm, or creating a custom panoramic LCD visualization for esp-pedal.
---

# Developing Effect Apps for `esp-pedal`

Every `esp-pedal` effect is a portable, zero-dependency C11 plugin written against `firmware/sdk/esp_pedal_sdk.h`. The exact same `.c` file runs in the native macOS/Linux desktop simulator and on the ESP32-S3 + ES8388 hardware (48 kHz mono float, 64-sample I2S DMA blocks).

## Hard Rules

1. **Real-time audio safety (`process_block`, `on_footswitch`, `update_leds`)**
   - Never call `malloc`, `calloc`, `realloc`, or `free`. Allocate all state once in `init()` via `ep_alloc_internal(host, bytes)` (fast SRAM for filter/DSP state) or `ep_alloc_psram(host, bytes)` (8 MB PSRAM for delay lines, loopers, reverb buffers), and free it in `deinit()` via `host->release(ptr)`.
   - Never block, lock, log, print, or touch files inside `process_block()`.
   - Process `n` samples (32 or 64) within the 1.333 ms block budget at 48 kHz (`EP_SAMPLE_RATE = 48000u`). Keep per-effect ESP32-S3 Core 1 load reasonable (typically 3%–12%).
   - `in` and `out` may alias (`in == out`); read `in[i]` into a local variable before writing `out[i]`.
   - Smooth all 3 knob parameters (`ctl->pot[0..2]`, normalized `0.0f..1.0f`) per sample to prevent zipper noise. Snap smoothed values on the first block (`init` sentinel `< 0.0f`).
   - Guard against `NaN`/`Inf` and denormals, clamp/soft-limit output to `[-1.0f, 1.0f]`, and add a DC blocker after any asymmetric nonlinearity.
   - Use 2x–4x oversampling for waveshapers/clippers so generated harmonics do not alias back into the audio band (see `firmware/effects/fx_overdrive.c`).
2. **Hardware & UX conventions**
   - **3 controls only (`EP_NUM_POTS = 3`):** mapped to 3 endless rotary encoders below the screen. Labels and live values are drawn on the OS bottom pot bar (`pot_names[3]` + `format_pot()`), never silkscreened on the chassis.
   - **Unique panoramic LCD visualization:** every effect has its own custom, audio-reactive visualization in the `640×106` app viewport (`y = 24..129`). The OS owns the top 24 px status strip (`y = 0..23`), the bottom 42 px pot bar (`y = 130..171`), and the 24-LED bar (`LEVEL` post-FX / `TUNER` pre-FX).
   - **Original naming & clean licensing:** never use trademarked brand or pedal names anywhere (filenames, C symbols, plugin `id`, display strings, comments, or docs). Use original descriptive names and MIT-compatible original DSP code.
   - **Strict C11:** compile cleanly with `-std=c11 -Wall -Wextra -Wpedantic` (and `-Werror` on simulator sources). Use `EP_PI` instead of `M_PI`.

## Step-by-Step Workflow

### 1. Create the DSP effect source
Create `firmware/effects/fx_<slug>.c` starting from `.cursor/skills/esp-pedal-effect/effect-template.c` (or inspect `firmware/effects/fx_overdrive.c` for an oversampled drive and `firmware/effects/fx_optical_vibe.c` for a modulated multi-stage filter).

Export exactly one descriptor named `ep_effect_descriptor`:
- `.magic = EP_EFFECT_MAGIC`
- `.sdk_version = EP_SDK_VERSION`
- `.id = "org.2bitornot2bit.<slug>"` (unique, lowercase, no trademarks)
- `.name = "<Display Name>"` (short, fits in top bar & picker tile)
- `.category = "Drive" | "Modulation" | "Time" | "Pitch" | "Filter" | "Voice" | "Utility"`
- `.pot_names = { "Param 1", "Param 2", "Param 3" }`
- `.format_pot` returning concise units (`"120 ms"`, `"4.2 Hz"`, `"-3.5 dB"`, `"65%"`)
- Optional `params[]` (`EP_PARAM_TOGGLE`, `EP_PARAM_ENUM`, `EP_PARAM_RANGE`) + `get_param` / `set_param` for mode switches or secondary parameters.

### 2. Wire into CMake and the simulator engine
Update these 5 files so the effect compiles and joins the Multi-FX chain:

1. **`firmware/native_sim/CMakeLists.txt`**
   Add `"<slug>:fx_<slug>.c"` to `FX_FILES`. CMake automatically compiles it with `-Dep_effect_descriptor=ep_fx_<slug>`.
2. **`firmware/mac_sim/src/ep_sim_api.h`**
   Increment `#define EP_SIM_NUM_EFFECTS` by 1.
3. **`firmware/mac_sim/src/ep_sim_engine.c`**
   - Declare `extern const ep_effect_t ep_fx_<slug>;`
   - Append `&ep_fx_<slug>` to `g_fx[]`
   - Insert its new index in `g_default_order[]` (drives/filters first, modulation middle, time/reverb last)
   - Append a 2-character code to `g_short_names[]` (e.g. `"RV"`, `"CM"`)
   - Append an estimated ESP32-S3 Core 1 CPU % to `g_cpu_pct[]`
   - Append musically useful initial `{ p0, p1, p2 }` knob values to `g_default_pots[][]`
4. **`firmware/native_sim/src/sim_main.c`**
   Append the matching `{ p0, p1, p2 }` row to `DEFAULT_POTS[][]`.
5. **`firmware/native_sim/src/ep_lcd_apps.c`**
   - Append a distinct `0xRRGGBBu` accent color to `APP_ACCENT[]` and `CHAIN_ACCENT[]`.
   - Implement `static void draw_app_<slug>(ep_gfx_t *g, const ep_lcd_frame_t *f, ep_rect_t vp)` using the 2D primitives in `firmware/native_sim/src/ep_gfx.h` (`ep_gfx_fill_rect`, `ep_gfx_round_rect`, `ep_gfx_line`, `ep_gfx_thick_line`, `ep_gfx_fill_circle`, `ep_gfx_arc`, `ep_gfx_radial_glow`, `ep_gfx_text*`).
   - Drive the animation from live frame data (`f->scope_in`, `f->scope_out`, `f->spec_db`, `f->smooth_level`, `f->time_sec`, `f->state[EP_ST_POT0..2]`).
   - Add a `case <new_index>:` branch inside `ep_lcd_render()`.

### 3. Build and verify
Run a clean Release build and the headless self-test against the included CC0 guitar & speech samples:

```sh
cmake -S firmware/native_sim -B firmware/native_sim/build -DCMAKE_BUILD_TYPE=Release
cmake --build firmware/native_sim/build -j
firmware/native_sim/build/esp-pedal-sim --self-test --samples-dir firmware/mac_sim/samples
```

Confirm before finishing:
- Zero compiler warnings and all self-test checks pass.
- Output stays finite (`nan_count == 0`) and bounded within `[-1.0, 1.0]` across extreme knob settings (`0.0` and `1.0`).
- Wet signal audibly differs from dry input, and toggling ON/OFF in the Multi-FX chain produces no clicks or DC offset.
- Custom LCD viewport renders cleanly inside `640×106` with no text clipping or overlap with the status strip (`y < 24`) or pot bar (`y >= 130`).
- If the user wants to test interactively on macOS, launch with `firmware/native_sim/run_mac.sh` or `firmware/native_sim/build/esp-pedal-sim --samples-dir firmware/mac_sim/samples`.
