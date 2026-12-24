# esp-pedal Mac simulator - live audio and GUI pedal mockup on macOS

The default simulator (`sim_main`) is an **offline** harness: it renders a synthesized guitar
signal through each effect, writes WAV files and CSV traces, and needs nothing but a C compiler.
It builds the same way on macOS and Linux:

```bash
cd firmware/sim
make                      # cc = Apple clang on macOS, gcc on Linux
./sim_main                # writes out/*.wav, out/*.csv, out/sim_run.log
python3 verify_results.py # accuracy / echo-timing checks -> out/verify.log
python3 plot_results.py   # -> media/dsp_sim_demo.png
```

To **play through the effects live** on a Mac (guitar -> USB audio interface -> effect -> speakers)
and to see a pedal mock-up (3 pots, 3 footswitches, 8 LEDs, screen), add the optional real-time
front end described below. It uses [miniaudio](https://miniaud.io) (single header, public domain /
MIT-0, CoreAudio back end on macOS, no dependencies) and optionally SDL2 for the GUI window.
These live front ends are notes/sketches; only the offline harness has been built and run so far.

## 1. Live audio with miniaudio

```bash
cd firmware/sim
curl -LO https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h
cc -std=c11 -O2 -Wall -o sim_live sim_live.c -lm \
   -framework CoreAudio -framework AudioToolbox -framework CoreFoundation
./sim_live delay        # or: overdrive / tuner
```

Sketch of the audio callback in `sim_live.c` (same `process_block`, 64-sample blocks):

```c
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#include "../sdk/esp_pedal_sdk.h"

static void audio_cb(ma_device *dev, void *out, const void *in, ma_uint32 frames)
{
    const float *src = (const float *)in;   /* interface input 1 = guitar */
    float *dst = (float *)out;
    static float bin[64], bout[64];
    for (ma_uint32 off = 0; off < frames; off += 64) {
        ma_uint32 n = frames - off < 64 ? frames - off : 64;
        for (ma_uint32 i = 0; i < n; i++) bin[i] = src[(off + i) * dev->capture.channels];
        if (n < 64) memset(bin + n, 0, (64 - n) * sizeof(float));
        g_fx->process_block(g_state, bin, bout, 64, &g_ctl);
        for (ma_uint32 i = 0; i < n; i++)
            for (ma_uint32 c = 0; c < dev->playback.channels; c++)
                dst[(off + i) * dev->playback.channels + c] = bout[i];  /* mono -> all outputs */
    }
}
```

Device setup: `ma_device_config_init(ma_device_type_duplex)`, `sampleRate = 48000`,
`capture.format = playback.format = ma_format_f32`, `periodSizeInFrames = 64`.
If macOS runs the interface at 44.1 or 96 kHz, set 48 kHz in *Audio MIDI Setup* or let
miniaudio resample.

Keyboard mapping while running (terminal in raw mode):

| Key | Action |
|---|---|
| `1` `2` `3` / `q` `w` `e` | pot 1..3 down / up (steps of 0.02) |
| `z` | FS_LEFT short press |
| `x` | FS_RIGHT short press (tap tempo in the delay) |
| `Z` / `X` | long press |
| `a` / `s` | hold start / hold end (FS_LEFT momentary freeze) |
| space | centre FS_BYPASS (host side: 10 ms soft mute) |
| `n` / `p` | next / previous effect |

Every 20 ms the main thread calls `update_leds()` and `get_status_text()` and prints the 8 LEDs
as ANSI coloured blocks plus the status line (note, cents, BPM).

## 2. GUI pedal mock-up with SDL2 (optional)

```bash
brew install sdl2
cc -std=c11 -O2 -o sim_gui sim_gui.c -lm $(sdl2-config --cflags --libs) \
   -framework CoreAudio -framework AudioToolbox -framework CoreFoundation
```

`sim_gui.c` draws a top view of the pedal: the 2.8" screen area (effect name, pot labels and values
via `format_pot()`, status text), three pot knobs (drag vertically with the mouse), three
footswitches (click = short press, hold mouse button = hold) and the 8 RGB LEDs in the colours
returned by `update_leds()`. Audio still comes from the miniaudio callback, so the GUI thread only
exchanges the control snapshot with the audio path.

## 3. Building effect plugins for the pedal (.epfx)

```bash
xtensa-esp-elf-gcc -c -O2 -std=c11 -fPIC -mlongcalls -ffunction-sections -fdata-sections \
    -I firmware/sdk firmware/effects/fx_delay.c -o fx_delay.o
xtensa-esp-elf-ld -r -o fx_delay.elf fx_delay.o
# package fx_delay.elf + manifest.json -> delay.epfx (zip container)
```

The on-device loader (Espressif `esp_elf`) looks up the exported symbol `ep_effect_descriptor`.
Check the exact compiler/relocation flags against the `esp_elf` component version in use; see
`docs/04-firmware-dsp-sdk.md`.

## Notes

* `M_PI` is not ISO C11, so the SDK defines `EP_PI`; the sources compile with `-std=c11` on clang and gcc.
* Timing numbers in the docs were measured on the Linux build box (x86-64). They are **desktop**
  numbers, not ESP32-S3 measurements.
