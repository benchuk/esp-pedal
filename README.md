# esp-pedal

Open-source, low-cost digital guitar multi-effects pedal built around the ESP32-S3,
by [2BitOrNot2Bit](https://2bitornot2bit.com).

- Blog post: [Designing a DIY Multi-FX Guitar Pedal on ESP32-S3](https://2bitornot2bit.com/blog/esp-pedal-open-source-esp32-s3-guitar-effects-pedal/)
- YouTube walkthrough: [Designing a DIY Multi-FX Guitar Pedal on ESP32-S3](https://youtu.be/58zi7oZO4vc)

![esp-pedal native simulator](media/simulator/mac_front.png)

## Features

- High-impedance guitar input and buffered output on 1/4" TS jacks, with a low-noise
  op-amp analog front end (input buffer, anti-aliasing and reconstruction filters).
- ES8388 24-bit / 48 kHz audio codec over I2S.
- Panoramic touchscreen for selecting, chaining and editing effects.
- Three parameter controls whose function is mapped by the active effect. The desktop
  simulator models them as endless rotary encoders (turn to change, push to reset).
- Addressable RGB LEDs for tuner, level meter, tap tempo and status.
- Three footswitches: next effect, master true bypass (latching relay), effect on/off.
- USB-C for power, charging, flashing and sideloading, plus a rechargeable LiPo battery
  and a 9 V DC center-negative input.
- 3D-printable stompbox enclosure.
- 17 real-time DSP effects written in portable C11, shared by the firmware and the
  desktop simulator.

## Gallery

### Simulator

| All effect screens | Multi-FX Chain Rack |
|:---:|:---:|
| ![All panoramic DSP effect screens](media/simulator/mac_grid.png) | ![Multi-FX Chain Rack and live routing editor](media/simulator/editor.png) |
| All custom panoramic DSP effect screens | Multi-FX Chain Rack and live routing editor |

### Hardware — Rev 2.0 4-layer PCB

| Top | Bottom |
|:---:|:---:|
| ![Rev 2.0 PCB top](media/pcb/pcb_top.png) | ![Rev 2.0 PCB bottom](media/pcb/pcb_bottom.png) |
| Top side | Bottom side |

### Schematic

![Top-level system schematic](media/schematic/sheet-1.png)

Top-level system schematic: power, MCU, codec, analog front end, and UI controls.

### Analog front-end simulations (ngspice)

| Frequency response | Input impedance |
|:---:|:---:|
| ![AFE frequency response](media/afe_frequency_response.png) | ![AFE input impedance](media/afe_input_impedance.png) |
| Loop, input-stage and output-stage gain vs frequency | Input impedance vs frequency |

## Effects

Overdrive, Fuzz, Octave Fuzz, Echo, Tape Delay, Flanger, Optical Vibe, Vox Morph,
Asym Drive, Mid Drive, Analog Chorus, Opto Tremolo, 4D Spatial, Poly Overtone,
Auto Wah, Phase Shifter, Pitch Vibrato, Rotary Cab, and a Chromatic Tuner.

Effects can be chained in a rack, switched on and off individually, and auditioned
alone with the SOLO button.

## Repository layout

| Path | Contents |
|---|---|
| `hardware/kicad/` | KiCad schematic and 4-layer PCB, BOM and fabrication outputs |
| `hardware/spice/` | ngspice simulations of the analog front end |
| `enclosure/` | Parametric enclosure CAD, STEP and STL files for 3D printing |
| `firmware/sdk/` | Effect SDK header used by every effect |
| `firmware/effects/` | DSP effect sources (portable C11) |
| `firmware/meters/` | Level, clipping and tuner metering helpers |
| `firmware/native_sim/` | Native desktop simulator (SDL2) for macOS and Linux |
| `firmware/mac_sim/` | Browser-based simulator, engine, tests and audio samples |
| `docs/` | Design notes for each step of the project |
| `media/` | Renders, PCB plots, SPICE plots and simulator screenshots |
| `.cursor/skills/esp-pedal-effect/` | AI agent skill and C11 template for building new effect apps |
| `AGENTS.md` | Cross-tool AI coding agent entry point |

## Build the native simulator

Requirements: CMake 3.16+, a C11 compiler, SDL2 and zlib.

```sh
cmake -S firmware/native_sim -B firmware/native_sim/build -DCMAKE_BUILD_TYPE=Release
cmake --build firmware/native_sim/build -j
firmware/native_sim/build/esp-pedal-sim --samples-dir firmware/mac_sim/samples
```

Run the headless self-test:

```sh
firmware/native_sim/build/esp-pedal-sim --self-test --samples-dir firmware/mac_sim/samples
```

On macOS, `firmware/native_sim/run_mac.sh` builds and launches the simulator
(install dependencies with `brew install cmake sdl2`).

### Simulator controls

- Left footswitch: next effect (loops through all effects). Middle: master bypass.
  Right: on/off for the selected effect.
- Top bar: tap an effect once to select it, tap it again to switch it on or off.
  `SOLO` auditions only the selected effect.
- Bottom bars: drag to change the three parameters, or turn the encoders below.
- `VOICE` loops speech clips for testing the voice effect. `LIVE IN` uses a live
  audio input (guitar interface or microphone).

## Developing new effects with AI

The repository ships a ready-to-use AI agent skill at
[`.cursor/skills/esp-pedal-effect/SKILL.md`](.cursor/skills/esp-pedal-effect/SKILL.md)
(plus a compilable C11 starter template at
[`effect-template.c`](.cursor/skills/esp-pedal-effect/effect-template.c) and
[`AGENTS.md`](AGENTS.md) for cross-tool discovery). Point Cursor, Claude Code,
Codex, or another AI coding assistant at the repo and ask it to build a new
effect — it covers the real-time C11 SDK, Multi-FX chain registration, custom
640×106 panoramic LCD visualization, and headless self-test verification.

## Audio samples

The simulator ships real guitar and speech recordings. The guitar clips are CC0 1.0
and the speech clips are LibriVox public-domain recordings. See
[`firmware/mac_sim/samples/SOURCES.md`](firmware/mac_sim/samples/SOURCES.md) for sources
and attribution.

## Status

Rev 2.0 design. The hardware has been designed and simulated but not yet built or
measured on the bench.

## License

Source code is released under the [MIT License](LICENSE).
Hardware design files are intended to be released under CERN-OHL-S.
Third-party audio samples keep their own CC0 / public-domain status as listed in
`firmware/mac_sim/samples/SOURCES.md`.

All effect names in this project are original, descriptive names.
