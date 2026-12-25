# AI Agent Instructions for `esp-pedal`

When asked to create, port, or modify a guitar/voice DSP effect app for `esp-pedal`, follow the full skill in [`.cursor/skills/esp-pedal-effect/SKILL.md`](.cursor/skills/esp-pedal-effect/SKILL.md) and start from [`.cursor/skills/esp-pedal-effect/effect-template.c`](.cursor/skills/esp-pedal-effect/effect-template.c).

## Project rules at a glance
- **Portable C11 DSP:** effects live in `firmware/effects/fx_<slug>.c`, target `firmware/sdk/esp_pedal_sdk.h` (48 kHz mono float, 64-sample blocks), and must be strictly real-time safe (no heap allocation in `process_block()`, no blocking/I/O).
- **Custom panoramic UI:** every effect gets its own audio-reactive `640×106` viewport renderer in `firmware/native_sim/src/ep_lcd_apps.c` using `ep_gfx.h`.
- **Trademark-free naming:** never use third-party brand or commercial pedal names in filenames, C symbols, IDs, UI text, or docs.
- **Verify every change:** build `firmware/native_sim` with CMake (`-Wall -Wextra -Wpedantic`) and run `esp-pedal-sim --self-test --samples-dir firmware/mac_sim/samples`.
