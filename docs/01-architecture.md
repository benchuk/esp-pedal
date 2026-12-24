# esp-pedal — Step 1: Core Hardware Architecture & Component Selection

*Open-source, low-cost ESP32-S3 digital guitar effects pedal — design notes for the 2bitornot2bit.com blog and 2BitOrNot2Bit YouTube series.*

Status: **Step 1 locked (rev B)** — updated with Ben's confirmed requirements: (1) standard **9 V DC center-negative** pedalboard power **plus** 1S LiPo battery and USB-C, and (2) a **center True Bypass stompbox footswitch** plus **two extra digital stompbox footswitches** (3 total). Ready for hand-off to Step 3 (analog front-end design & SPICE). Prices are LCSC prices (USD) checked on 2026-12-23 and will change. Nothing has been ordered.

Previous draft kept for reference: `docs/research/01-architecture.step1-draft-v1.md`.

---

## 1. System overview

The pedal is a mono guitar processor built around an **ESP32-S3** module. The guitar enters a 1/4" TS jack, passes through a high-impedance (Hi-Z) buffer and anti-alias filter, is digitized by the I2S codec, processed in real time by effect "apps", and leaves through the DAC, an output buffer and the second 1/4" jack.

- **Power:** standard **9 V DC center-negative** 2.1 × 5.5 mm barrel jack (standard 2.1 mm center-negative pedal style, daisy-chain friendly), **or** internal **1S LiPo** for portable use; **USB-C** charges the LiPo and is the native-USB connection for flashing and sideloading apps.
- **Bypass:** the **center** soft-touch momentary footswitch toggles a **DPDT latching relay** between effect and **true bypass** (input jack physically connected to output jack when bypassed or unpowered).
- **Extra footswitches:** **left** and **right** soft-touch momentary footswitches for hands-free control while playing (effect/preset change, tap tempo, looper, freeze ...), exposed to apps through the SDK.
- **Controls/UI:** 3 potentiometers mapped by the active app, a 2.8" capacitive touchscreen, and 8 on-board addressable RGB LEDs (tuner, meter, tap tempo, status). Wi-Fi is used for an app store / OTA.

```mermaid
flowchart LR
  GTR[Guitar 1/4in TS IN] --> BYP{DPDT latching relay<br/>true bypass}
  BYP -- bypass --> OUT[Amp 1/4in TS OUT]
  BYP -- effect --> HIZ[Hi-Z input buffer<br/>+ gain + anti-alias LPF]
  HIZ --> ADC[ES8388 ADC]
  ADC -- I2S --> MCU[ESP32-S3-WROOM-1-N16R8<br/>dual LX7 240MHz, 8MB PSRAM<br/>Wi-Fi/BLE, USB-OTG]
  MCU -- I2S --> DAC[ES8388 DAC]
  DAC --> OBUF[Output buffer<br/>+ reconstruction LPF] --> BYP
  POTS[3x 10k pots] -- ADC1 --> MCU
  FSC[Center footswitch<br/>FS_BYPASS] --> MCU
  FSL[Left footswitch FS_LEFT] --> MCU
  FSR[Right footswitch FS_RIGHT] --> MCU
  MCU -- 2 GPIO --> RDRV[Relay H-bridge driver] --> BYP
  LCD[2.8in IPS TFT ILI9341 SPI] -- SPI --> MCU
  TP[Capacitive touch FT6336 I2C] -- I2C --> MCU
  MCU -- I2C --> CODEC[ES8388 control]
  MCU -- RMT --> LEDS[8x SK6812MINI-E RGB LEDs]
  USBC[USB-C] -- D+/D- --> MCU
  DC9[9V DC barrel<br/>center-negative] --> PWR[Dual-source power tree]
  USBC --> PWR
  BAT[1S LiPo] <--> PWR
  PWR --> MCU
  PWR --> HIZ
```

## 2. MCU comparison

| | ESP32-S3-WROOM-1-N16R8 | ESP32-P4 (ESP32-P4NRW32 chip) |
|---|---|---|
| LCSC | **C2913202** (stock ~6.9k) | C22387510 (bare chip, **stock 0** on LCSC; needs external flash, crystal, and a Wi-Fi companion) |
| Price (LCSC, qty 1) | ~$5.47 (qty 30 ~$4.27) | ~$6.02 chip only, plus flash + ESP32-C6 for Wi-Fi |
| CPU | 2x Xtensa LX7 @ 240 MHz, PIE SIMD, FPU | 2x RISC-V HP @ 400 MHz, PIE SIMD, FPU (+ LP core) |
| Memory | 16 MB flash, 8 MB Octal PSRAM | up to 32 MB in-package PSRAM (variant dependent), external flash |
| Wireless | Wi-Fi 2.4 GHz + BLE 5 | none (needs companion chip) |
| USB | native USB-OTG + USB-Serial-JTAG | USB OTG HS |
| Audio | 2x I2S | I2S |
| Ecosystem | very mature (ESP-IDF, esp-dsp, ADF, Arduino) | newer, fewer audio boards |

**Recommendation: ESP32-S3-WROOM-1-N16R8.** For guitar DSP at 48 kHz (mono in/out, block sizes of 32–64 samples) two 240 MHz cores with SIMD and FPU are ample for several chained effects, reverbs and delays (8 MB PSRAM holds long delay/reverb buffers). It has Wi-Fi/BLE for the app store, native USB-OTG for flashing/sideloading, is a complete pre-certified module, and is cheap. The P4 is faster but lacks radio, is not available as a stocked module on LCSC, and would raise cost and complexity. (Cheaper fallback: ESP32-S3-WROOM-1-N8R8, C2913201, ~$5.14 — same PSRAM, half the flash.)

## 3. Audio codec / ADC+DAC comparison

| Option | LCSC | Price (qty 1) | Stock (LCSC) | ADC SNR/DR | DAC SNR/DR | 24-bit/48k | Config | Supplies | Notes for guitar |
|---|---|---|---|---|---|---|---|---|---|
| **ES8388** | **C365736** | ~$1.11 | ~29k | 95 dB | 96 dB | yes (8–96 kHz) | I2C, needs MCLK | 1.8–3.3 V | One chip, PGA on inputs, headphone amp, official Espressif driver (esp_codec_dev / ESP-ADF, used on LyraT). Full-scale ≈1 Vrms at 3.3 V. QFN-28. |
| PCM1808 + PCM5102A | C55513 + C107671 (also C1520792 PCM5102APW) | ~$0.64 + ~$1.71 | PCM1808 ~40k; **PCM5102A ~2 (C107671), 0 (C1520792)** | 99 dB | 112 dB | yes | pin-strapped, no I2C | PCM1808 needs 5 V analog + 3.3 V digital and SCKI; PCM5102A 3.3 V, internal PLL from BCK | Excellent DAC, no control overhead, but two chips, 5 V analog rail for ADC, and **DAC currently out of stock at LCSC**. |
| ES8389 | C22380673 | ~$0.87 | ~12.7k | (not checked) | (not checked) | yes | I2C | low-power | Newer, cheaper; driver support less proven than ES8388. Candidate alternate footprint. |
| WM8960 | C18752 | ~$11.29 | 0 | 94 dB | 98 dB | yes | I2C | 3.3 V | Good but expensive and out of stock. |
| TLV320AIC3204 | C24109 | ~$1.87 | ~50 | ~93 dB | ~100 dB | yes | I2C, complex register maps | multi-rail | Flexible mini-DSP, but low stock and complex setup. |
| CS4272 | C2151111 | ~$4.51 | ~1.6k | 114 dB DR | 114 dB DR | yes (to 192k) | I2C/SPI or stand-alone | 5 V analog (VA 3.3–5 V), differential I/O | Best performance, but costs ~4x ES8388 and needs differential analog front-end. |

**Recommendation: ES8388 (C365736).** Cheapest all-in-one option with solid stock and first-party ESP-IDF driver support; its 95/96 dB is well above what a guitar signal chain (pickups, cables, amp) needs, and the input PGA helps with level matching. **Caveat:** its dynamic range is the lowest of the group; if listening tests show hiss, the pin-compatible-in-spirit upgrade path is CS4272 or PCM1808+PCM5102A (keep I2S wiring generic). Latency is dominated by DMA block size, not the codec: at 48 kHz a 32-sample block is 0.67 ms per direction.


## 4. Touchscreen

| Option | Pros | Cons |
|---|---|---|
| **2.8" IPS 240x320 SPI (ILI9341) + capacitive touch (FT6336, I2C)** | Phone-like feel, multi-touch/gestures, IPS viewing angle, SPI needs few pins, LVGL support | ~$7–11, slightly larger |
| 2.4" SPI TFT + capacitive (ST7789 + FT6336) | Smaller, fits tighter layout | Fewer cheap capacitive modules on AliExpress |
| 2.8"/2.4" resistive (XPT2046) | Very cheap (~$4–5) | Needs stylus/pressure, worse feel, extra SPI CS/IRQ pins |

**Recommendation: 2.8" IPS capacitive (ILI9341 + FT6336).** Fits a wide stompbox next to 3 pots and 3 footswitches, and capacitive touch suits finger operation. Resistive remains the budget fallback.

### AliExpress listings (off-board parts)

Verification method: each URL was checked against AliExpress page data and/or the search-engine listing title. Note that direct page fetches started returning an AliExpress anti-bot challenge part-way through, so for some items verification rests on the search-indexed title. **None of the links is item 32270351330.**

| Part | Link | Listing title (as indexed) | Verification | Notes |
|---|---|---|---|---|
| 2.8" IPS capacitive touch TFT | https://www.aliexpress.com/item/1005006006476644.html | "New 2.8 Inch LCD Capacitive Touch Screen TFT Display Module 240*320 IPS Full Viewing Angle Adopt 4W-SPI Serial ILI9341V 5V" | Page data captured earlier (og:title present, 6 images) + search title | Listing has variants incl. "NO Touch Screen" — **select the capacitive-touch variant**; confirm FT6336 touch controller on arrival. ~US$7.6 |
| 2.8" IPS capacitive touch TFT (Elecrow) | https://www.aliexpress.com/item/1005009194941132.html | "Elecrow 2.8 inch SPI Module IPS TFT Capacitive Touch Screen 240x320 Driver ILI9341 for Consumer Electronics Industrial Fields" | Search-indexed title only (direct fetch hit anti-bot page) | Branded alternative |
| 2.4" capacitive touch TFT (alternative size) | https://www.aliexpress.com/item/1005006106392662.html | "New 2.4 inch capacitive touch screen module IPS HD SPI serial LCD capacitive screen ST7789 driver" | Third-party mirror (imall) citing this AliExpress ID; not directly fetched | Only if 2.4" is preferred |
| Soft-touch momentary footswitch | https://www.aliexpress.com/item/1005004646906063.html | "10PCS Momentary Soft Touch Foot Switch SPST Normally Open 2 PIN Stomp Box Push Button Footswitch for Guitar Effect Pedal" | Page data captured (og:title + image names) + search title | ~C$2.07/pc in 10-pack |
| 1/4" (6.35 mm) mono jack, PCB/panel mount | https://www.aliexpress.com/item/1005001645696894.html | "6.35mm Mono Female Audio Jack PCB Chassis Panel Mount Connector 1/4Inch 6.35mm 3Pin Microphone Headphone Speaker Socket Adapter" | Page data captured (og:title + image names) + search title | Qty 2 (in + out). Check switching contact for input-jack battery switching if desired |
| 1/4" jack alternative (pedal type) | not yet verified | "DAIERBUMP 10PCS 6.35MM Electric Guitar Input Jack ... For Pedal" (found only as aliexpress.us long-form ID 3256806980053255) | **Not verified** in required format | Convert/verify later |
| 3x 10k linear pots (9 mm vertical, PCB) | https://www.aliexpress.com/item/1005006914646824.html | "5PCS 09 Type RV09 Vertical Single 3Pin B10K B103 ... D Shaft Length 18MM" | Page data captured (og:title + image names) + search title | PCB-mount; choose B10K variant |
| 3x 10k linear pots (WH148 panel, 15 mm shaft) | https://www.aliexpress.com/item/1005008354371696.html | "2pcs WH148 B10K B20K ... 3pin 15mm ... + knob" | Search-indexed title only | Panel-mount alternative incl. knob |


## 5. Power tree (rev B: 9 V DC center-negative + LiPo + USB-C)

### 5.1 Requirements
- Standard **2.1 × 5.5 mm** barrel jack, **center-negative** (center pin = GND, sleeve = +9 V), so the pedal can share a daisy-chain cable with other pedals.
- Target draw **≤ 250–300 mA at 9 V**, so it runs from any standard 300–500 mA isolated or daisy-chain output.
- Input protection: reverse-polarity P-MOSFET, TVS, series ferrite + LC pi-filter.
- Clean 9 V analog rail (gives +4.5 V VREF bias and full pedalboard headroom), separate clean digital rails.
- No back-feed between 9 V DC, USB-C 5 V and the LiPo.

### 5.2 Power tree diagram

```mermaid
flowchart LR
  DC[9V DC barrel jack<br/>center = GND, sleeve = +9V] --> PMOS[P-MOSFET reverse<br/>polarity protection AO3401A]
  PMOS --> TVS[SMBJ12A TVS]
  TVS --> PI[Ferrite bead + LC pi-filter]
  PI --> V9P[V9_PROT ~9V]
  V9P --> OR1{Ideal-diode OR #1<br/>2x AO3401A}
  BST9[TLV61046A boost 1MHz<br/>to ~10.3V, EN auto] --> OR1
  OR1 --> PI2[LC filter] --> A9[9V_A analog rail<br/>capacitance multiplier + RC/LC<br/>optional 9V LDO LR8352A-T90]
  A9 --> VREF[4.5V VREF buffer]
  A9 --> OPA[Op-amps at 9V]
  A9 --> L33A[ME6211C33 low-noise LDO<br/>3V3_A codec analog]
  V9P --> BUCK[TPS562201 sync buck 580kHz<br/>to 5.0V]
  BUCK --> OR2{Ideal-diode OR #2<br/>2x AO3401A}
  USB[USB-C 5V VBUS] --> OR2
  OR2 --> CHG[BQ24074 power-path charger<br/>IN up to 10.5V]
  BAT[1S LiPo + DW01A/FS8205A] <--> CHG
  CHG -- SYS --> D33[AP2112K-3.3<br/>3V3_D digital]
  CHG -- SYS --> BST9
  CHG -- SYS --> BST5[TPS61023 boost<br/>to 5V LEDs]
  D33 --> ESP[ESP32-S3, LCD logic, touch, codec digital]
  BST5 --> LEDS[SK6812MINI-E via 74AHCT buffer]
```

### 5.3 How each source is handled

| Scenario | Analog 9V_A | Digital | LiPo |
|---|---|---|---|
| **9 V DC plugged in** | V9_PROT → ideal-diode OR → LC filter → capacitance multiplier → **9V_A** (≈ 8.7–8.9 V, very low ripple). The TLV61046A boost is switched off by hardware while 9 V is present (see below), so it does not fight the 9 V input. | V9_PROT → TPS562201 buck → 5 V → ideal-diode OR → BQ24074 IN → SYS → AP2112K-3.3 → 3V3_D | Charged from the buck's 5 V through the BQ24074 (charge current limited, see 5.5) |
| **USB-C only** | LiPo/SYS → TLV61046A boost → ~10.3 V → OR → filter → 9V_A | USB 5 V → OR → BQ24074 → SYS → 3V3_D | Charged from USB |
| **Battery only (portable)** | LiPo → BQ24074 SYS → TLV61046A boost (~1 MHz) → ~10.3 V → LC filter → capacitance multiplier → **9.0 V analog** (clean), then ME6211C33 → 3V3_A for the codec | SYS → AP2112K-3.3 → 3V3_D (SYS is 3.0–4.2 V on battery; AP2112 dropout ~250 mV at 600 mA, so 3.3 V holds down to ~3.55 V battery — below that the rail follows the battery minus dropout, still above the ESP32-S3 3.0 V minimum) | Discharging |
| **9 V + USB both plugged** | as 9 V case | Both 5 V sources feed OR #2; the higher one wins, the other is blocked by its ideal diode | Charged |

**Ideal-diode OR-ing (no back-feed):** each OR uses AO3401A P-MOSFETs in an "ideal diode" arrangement (gate tied so the FET conducts only when its source is higher than the common output), giving ~20–60 mV drop instead of a Schottky's 0.3–0.4 V. This blocks: USB → buck output, buck → USB VBUS, boost → 9 V input, and 9 V input → boost output. The BQ24074 itself prevents the battery from feeding back into its IN pin.

**Boost auto-disable (recommended):** to avoid the boost wasting battery-path power when 9 V is present, the TLV61046A EN pin is pulled low by a small N-MOSFET (AO3400A) whose gate is driven from V9_PROT through a divider. With 9 V present the boost is off; with no 9 V it is enabled. This is hardware-only (no GPIO).

**Why a capacitance multiplier for 9V_A instead of a 9 V LDO:** a 9 V LDO needs ~0.5–1.5 V dropout headroom (78L09-type parts need ~1.7–2 V), which a 9.0 V input cannot provide. A capacitance multiplier (NPN + RC on the base, dropout ≈ VCE(sat) + small) turns ripple into a very low output impedance with only ~0.1–0.3 V drop, and works from both the ~9 V input and the ~10.3 V boost. If a regulated 9.0 V is preferred, the optional **LR8352A-T90** (9 V, 100 mA, C51949442) can be fitted *only after* the boost (10.3 V in), with the 9 V input path feeding it through the OR; verify dropout on the bench. The previous low-stock **ME6211C50 (5 V) is no longer used**.

### 5.4 Parts (LCSC, checked 2026-12-23)

| Function | Part | LCSC | Price (USD) | Stock |
|---|---|---|---|---|
| 9 V DC barrel jack 2.1 × 5.5 mm (2.0 mm center pin, 6.3–6.4 mm barrel), THT right-angle | DC-005-A200 (XUNPU) | **C720557** | ~$0.14 (qty 5) | ~97.9k |
| same, cheaper alternative | DC-005-2.0 (HanElectricity) | C22459640 | ~$0.03 (qty 20) | ~17.0k |
| Reverse-polarity P-MOSFET (also ideal-diode OR) | AO3401A | **C15127** | ~$0.08 | ~1.13M |
| TVS, 12 V standoff, unidirectional | SMBJ12A | **C726821** | ~$0.04 | ~5.9k |
| Ferrite bead 600 Ω @100 MHz, 0805 | MPZ2012S601AT000 | **C21519** | ~$0.03 | ~133k |
| Buck 9 V → 5 V, 2 A synchronous, 580 kHz | TPS562201DDCR | **C90061** | ~$0.055 (qty 10) | ~619k |
| Buck alternative | SY8120B1ABC | C88474 | ~$0.17 | ~24.8k |
| Boost LiPo → ~10.3 V, 1 MHz, with isolation switch | TLV61046ADBVR | **C464815** | ~$0.72 | ~23.7k |
| Boost alternative (cheap) | MT3608 | C84817 | ~$0.05 | ~145k |
| Power-path Li-ion charger (IN 4.35–10.5 V) | BQ24074RGTR | **C54313** | ~$2.17 | ~3.5k |
| Battery protection | DW01A + FS8205A | C2927799 + C2830320 | ~$0.03 + ~$0.05 | ~29k / ~131k |
| 3.3 V digital LDO | AP2112K-3.3TRG1 | **C51118** | ~$0.17 | ~7.1k |
| 3.3 V low-noise analog LDO (codec) | ME6211C33M5G-N | **C82942** | ~$0.05 | ~168k |
| Optional 9 V LDO | LR8352A-T90 | C51949442 | ~$0.08 | ~21.3k |
| 5 V LED boost (from SYS) | TPS61023DRLR | C919459 | ~$0.30 | ~5.8k |
| LED level shifter | SN74AHCT1G125DBVR | C7484 | ~$0.13 | ~13k |
| USB-C receptacle | TYPE-C16PIN | C393939 | ~$0.06 | ~396k |
| N-MOSFET (boost EN gate, relay H-bridge) | AO3400A | C20917 | ~$0.08 | ~639k |

Notes: the DC-005 jack family lists center-pin diameters 1.65 / 2.0 / 2.35 / 2.5 mm; the "2.0" pin is the common fit for 2.1 mm plugs — confirm fit with a real 2.1 mm center-negative plug. **Center-negative wiring:** jack center pin → GND, sleeve → P-MOSFET input (positive). TPS562201DDCT (C2863595) showed 0 stock, so the DDCR reel variant C90061 is used.

### 5.5 Current budget at 9 V (target ≤ 250–300 mA)

Estimated, to be confirmed by measurement on the prototype:

| Load | Rail | Current on its rail | Equivalent at 9 V |
|---|---|---|---|
| ESP32-S3, Wi-Fi on, average (TX peaks higher, buffered by caps) | 3V3_D | ~110 mA | |
| LCD logic + backlight (PWM-dimmed) | 3V3_D / backlight | ~40 mA | |
| Codec digital + touch | 3V3_D | ~10 mA | |
| **3V3_D subtotal** | | **~160 mA** → ~0.53 W | via LDO from SYS, SYS from 5 V buck (~90 % eff.) → **~70 mA** |
| 8 RGB LEDs, firmware-limited average | 5 V LED | ~40 mA → 0.2 W | via 5 V boost from SYS → **~30 mA** |
| Analog: op-amps, VREF, codec analog | 9V_A / 3V3_A | ~25 mA | **~25 mA** |
| LiPo charging at ~150 mA (only while charging) | BAT | 150 mA × 4.2 V ≈ 0.63 W | **~80 mA** |
| Quiescent (BQ24074, bucks, dividers) | | | **~5–10 mA** |
| **Total, not charging** | | | **≈ 130–140 mA** |
| **Total, charging at ~150 mA** | | | **≈ 210–220 mA** |

Result: within the 250–300 mA budget with margin. Rules: set BQ24074 charge current to ~150–200 mA when powered from 9 V (USB charging can be higher); firmware caps LED brightness; Wi-Fi TX peaks are handled by bulk capacitance on SYS/3V3_D.

### 5.6 Noise isolation and grounding
- 9 V input: TVS after the reverse-polarity FET, then ferrite bead + LC pi-filter to keep daisy-chain and supply noise out.
- Switchers at ≥ 580 kHz (buck 580 kHz, boost ~1 MHz, LED boost ~1 MHz), all far above the audio band; analog rail gets an extra LC filter plus the capacitance multiplier.
- Separate regulators for analog (9V_A, 3V3_A) and digital (3V3_D); LED 5 V boost is separate from analog.
- **Grounding:** star ground at the DC jack / input ground area; analog ground and digital ground are partitioned pours joined at one point near the codec; audio jack sleeves bond to analog ground; keep relay coil drive traces away from audio.
- Daisy-chain hum: the pedal shares ground with other pedals through the DC plug; the input filter and star ground reduce coupling. Optional ground-lift is **not** used (safety/consistency).

## 6. Controls, footswitches, RGB LEDs and True Bypass

### 6.1 Three stompbox footswitches

| Footswitch | Name | Function |
|---|---|---|
| **Center** | `FS_BYPASS` | Toggles **Effect ON ↔ True Bypass** through the DPDT latching relay, with anti-pop mute. Also: long-press → tuner (proposal). |
| **Left** | `FS_LEFT` (FS_A) | Digital momentary footswitch for hands-free control: previous preset/effect, looper, etc. (app-defined) |
| **Right** | `FS_RIGHT` (FS_B) | Digital momentary footswitch: next preset/effect, tap tempo, freeze, etc. (app-defined) |

- All three are the same **soft-touch momentary SPST normally-open** stomp switch (AliExpress 10-pack, see section 4). **BOM quantity = 3.**
- Each input: 10 kΩ pull-up to 3V3_D, 100 nF to GND (RC debounce, τ ≈ 1 ms) and an ESD protection diode/TVS array to 3V3_D/GND at the connector; firmware debounce ~5–10 ms.
- **SDK events for apps:** `SHORT_PRESS`, `DOUBLE_TAP`, `LONG_PRESS`, `HOLD` / `RELEASE`, with timestamps (for tap tempo). Left/right defaults are configurable per app/preset; the center switch is reserved for bypass but its long-press can be mapped.
- Relay state is stored in firmware; on power-up the relay is driven to the bypass state (safe default). Because the relay is latching it keeps its last state when unpowered — firmware always issues a defined pulse at boot.

### 6.2 True Bypass relay
- **Hongfa HFD4/5-LSR**, LCSC **C5298146**, SMD, DPDT, **5 V, 1-coil latching** (datasheet: "L: 1 coil latching"), coil 250 Ω, ~100 mW → ~20 mA for a ~20–50 ms pulse only. **Stock ~427**, ~$1.43. Replaces the out-of-stock HFD4/3-LSR (C19078074, stock 0).
- Through-hole alternative: Hongfa **HFD2/005-M-L2**, LCSC **C399485**, DPDT, 5 V, stock ~165, ~$2.26 (20.2 × 10.2 mm; "L2" = 2-coil latching → needs SET and RESET pins, same 2 GPIOs).
- Single-coil latching needs polarity reversal: **H-bridge of 4 transistors** (2 × AO3400A N-MOS + 2 × AO3401A P-MOS, or 4 × AO3400A with gate drivers) controlled by **2 GPIOs**; pulse ~30 ms, then both off.
- Coil supply: 5 V from the LED/5 V boost rail (always available on battery and on 9 V). 5 V coil needs ≥ 3.75 V pick-up — OK.
- **True bypass wiring:** relay released/reset = bypass: pole 1 connects IN jack tip → OUT jack tip directly; pole 2 disconnects the effect output. Relay set = effect: IN → input buffer, output buffer → OUT. With **no power**, the latching relay stays in bypass, and the boot routine forces bypass.
- **Optional buffered trails:** a second small relay or analog switch could keep delay/reverb tails; not in the baseline.

### 6.3 Soft-mute anti-pop
Around every relay switch: (1) mute the codec DAC output (ES8388 DAC mute / soft-mute register) and/or fade the DSP output over ~5 ms, (2) pulse the relay, (3) wait ~10 ms for contact bounce to settle, (4) unmute/fade in over ~5–10 ms. Optionally a JFET/analog mute on the analog output. Pop-suppression resistors (e.g. 1 MΩ to bias) keep both sides at the same DC level so the relay switches at equal potential.

### 6.4 Other controls
- **Pots:** 3 × 10 kΩ linear, 9 mm PCB-mount vertical (RV09 type), ends to 3V3_D/GND, wiper to ADC1 with 100 nF.
- **RGB LEDs:** 8 × SK6812MINI-E (C5149201), one RMT channel, 74AHCT buffer.

### 6.5 Enclosure note (3 footswitches)
Three footswitches in a row need a **wide enclosure**: e.g. Hammond **1590BB** (~119 × 94 mm) is tight for 3 switches + 3 pots + 2.8" screen; **1590XX** (~145 × 121 mm) fits comfortably; preferred for this open-source build is a **custom 3D-printed wide stompbox** (~160–180 mm wide × ~120 mm deep) with the screen and pots on the top half and the three footswitches along the bottom edge. Layout, hole spacing and lid design are decided in the enclosure step.

## 7. ESP32-S3 GPIO pin map (rev B)

Constraints checked against the Espressif datasheets (saved in `docs/research/`):
- **Octal PSRAM (N16R8): GPIO35, GPIO36, GPIO37 are connected to the PSRAM and not available.** GPIO33/GPIO34 are not bonded out on the WROOM-1 module.
- **Strapping pins: GPIO0, GPIO3, GPIO45, GPIO46** — left unused (GPIO0 kept for the BOOT button).
- **USB: GPIO19 (D−), GPIO20 (D+).** **UART0 console: GPIO43/GPIO44** reserved.
- Analog inputs use **ADC1 (GPIO1–GPIO10)** because ADC2 is unusable while Wi-Fi is active.

| GPIO | Function | Peripheral | Notes |
|---|---|---|---|
| 1 | POT1 wiper | ADC1_CH0 | |
| 2 | POT2 wiper | ADC1_CH1 | |
| 3 | — | strapping | unused |
| 4 | POT3 wiper | ADC1_CH3 | |
| 5 | Battery voltage sense | ADC1_CH4 | divider |
| 6 | I2C SDA | I2C0 | touch FT6336 + codec ES8388 |
| 7 | I2C SCL | I2C0 | |
| 8 | Touch INT | GPIO IRQ | |
| 9 | **FS_BYPASS** (center footswitch) | GPIO input, pull-up | RC debounce + ESD |
| 10 | LCD CS | SPI2 | |
| 11 | LCD MOSI | SPI2 | |
| 12 | LCD SCLK | SPI2 | |
| 13 | LCD DC | GPIO | |
| 14 | LCD RST | GPIO | |
| 15 | I2S MCLK | I2S0 | |
| 16 | I2S BCLK | I2S0 | |
| 17 | I2S WS/LRCK | I2S0 | |
| 18 | I2S DOUT (to DAC) | I2S0 | |
| 19 | USB D− | USB-OTG | reserved |
| 20 | USB D+ | USB-OTG | reserved |
| 21 | LCD backlight PWM | LEDC | |
| 35–37 | — | Octal PSRAM | **not available** |
| 38 | I2S DIN (from ADC) | I2S0 | |
| 39 | RGB LED data | RMT | via 74AHCT buffer |
| 40 | Relay H-bridge A | GPIO | latching relay |
| 41 | Relay H-bridge B | GPIO | latching relay |
| 42 | **FS_LEFT** | GPIO input, pull-up | RC debounce + ESD |
| 43/44 | UART0 TX/RX | console | reserved |
| 45, 46 | — | strapping | unused |
| 47 | **FS_RIGHT** | GPIO input, pull-up | RC debounce + ESD |
| 48 | Power-source sense (9 V DC present) | GPIO input | divider from V9_PROT through a small N-MOS/divider; optional, can be omitted |
| 0 | BOOT button | strapping | reserved |

**Result:** all 3 footswitches, relay driver, power sense, pots, screen, touch, codec, LEDs and USB fit. **No use of GPIO35–37, no use of strapping pins, USB and UART0 preserved — zero conflicts.** Spare: none fully free except GPIO0 (BOOT); if more pins are needed, the touch INT or power-sense can be dropped (touch can be polled over I2C), or the LCD RST can share the system reset.

## 8. Recommended core stack & preliminary BOM (rev B, per unit, rough)

Confirmed defaults: MCU **ESP32-S3-WROOM-1-N16R8 (C2913202)**, codec **ES8388 (C365736)**, screen **2.8" IPS capacitive (ILI9341 + FT6336)**, **3 × 9 mm PCB-mount 10 kΩ linear pots**, **8 × SK6812MINI-E (C5149201)**.

| Item | Part | LCSC / source | Qty | Unit USD | Ext. USD |
|---|---|---|---|---|---|
| MCU module | ESP32-S3-WROOM-1-N16R8 | C2913202 | 1 | 5.47 | 5.47 |
| Codec | ES8388 | C365736 | 1 | 1.11 | 1.11 |
| Charger, power-path | BQ24074RGTR | C54313 | 1 | 2.17 | 2.17 |
| Battery protection | DW01A + FS8205A | C2927799 + C2830320 | 1+1 | 0.08 | 0.08 |
| 9 V buck → 5 V | TPS562201DDCR | C90061 | 1 | 0.06 | 0.06 |
| Boost → ~10.3 V (analog, battery mode) | TLV61046ADBVR | C464815 | 1 | 0.72 | 0.72 |
| Boost → 5 V (LEDs) | TPS61023DRLR | C919459 | 1 | 0.30 | 0.30 |
| LDOs | AP2112K-3.3, ME6211C33 | C51118, C82942 | 2 | ~0.11 | 0.22 |
| Reverse protection + ideal-diode OR + H-bridge P-FETs | AO3401A | C15127 | 6 | 0.08 | 0.48 |
| N-MOSFETs (H-bridge, boost EN) | AO3400A | C20917 | 3 | 0.08 | 0.24 |
| TVS | SMBJ12A | C726821 | 1 | 0.04 | 0.04 |
| Ferrite beads | MPZ2012S601AT000 | C21519 | 3 | 0.03 | 0.09 |
| 9 V DC jack | DC-005-A200 | C720557 | 1 | 0.14 | 0.14 |
| USB-C | TYPE-C16PIN | C393939 | 1 | 0.06 | 0.06 |
| RGB LEDs | SK6812MINI-E | C5149201 | 8 | 0.08 | 0.65 |
| LED buffer | SN74AHCT1G125 | C7484 | 1 | 0.13 | 0.13 |
| True bypass relay (latching DPDT) | HFD4/5-LSR | C5298146 | 1 | 1.43 | 1.43 |
| Op-amps (analog front-end, Step 3) | TLV9002IPWR (placeholder) | C398359 | 2 | 0.24 | 0.48 |
| Passives, transistors for capacitance multiplier, ESD, connectors | various | LCSC | — | — | ~1.80 |
| **On-board electronics subtotal** | | | | | **~15.7** |
| Touchscreen 2.8" capacitive | AliExpress 1005006006476644 | off-board | 1 | ~7.6 | 7.6 |
| Soft-touch momentary footswitches | AliExpress 1005004646906063 | off-board | **3** | ~2.1 | 6.3 |
| 1/4" jacks | AliExpress 1005001645696894 | off-board | 2 | ~0.5 | 1.0 |
| Pots 9 mm PCB | AliExpress 1005006914646824 | off-board | 3 | ~0.25 | 0.75 |
| LiPo 1S ~2000 mAh (103450) | AliExpress (not yet verified) | off-board | 1 | ~4–7 | ~5 |
| PCB + wide 3D-printed enclosure | JLCPCB / printed | | | | ~4–6 |
| **Estimated total per pedal** | | | | | **~US$40–43** (excl. shipping, assembly fees, JLCPCB extended-part loading fees) |

Previous estimate (rev A, battery/USB only, 1 footswitch) was ~US$34–37; the increase is mainly the two extra footswitches, the 9 V input/protection parts and the second boost.

## 9. Step 1 decisions — status

| Decision | Status |
|---|---|
| MCU ESP32-S3-WROOM-1-N16R8 | Confirmed |
| Codec ES8388 | Confirmed |
| Screen 2.8" IPS capacitive | Confirmed |
| Pots 3 × 9 mm PCB 10 kΩ linear | Confirmed |
| LEDs 8 × SK6812MINI-E | Confirmed |
| Power: 9 V DC center-negative + LiPo + USB-C | Confirmed (rev B) |
| Analog rail | **9 V analog** (from 9 V input or boosted battery), +4.5 V VREF |
| Bypass: center footswitch + DPDT latching relay true bypass | Confirmed (rev B) |
| 3 footswitches (left, center, right) | Confirmed (rev B) |

Open for Step 3: exact input buffer topology (JFET vs op-amp), gain range, anti-alias filter order, output buffer and mute circuit — all to be designed and simulated in SPICE at 9 V analog supply.

## 10. Open items / not yet done

- AliExpress: some listings were verified only via search-indexed titles because AliExpress returned an anti-bot page; re-check in a browser before publishing. LiPo battery listing still needs a verified link.
- Bench checks needed: DC jack fit with a real 2.1 mm center-negative plug; capacitance-multiplier vs optional 9 V LDO noise; real current draw vs the estimate in 5.5; relay polarity/pulse timing.
- Relay stock C5298146 (~427) is modest — re-check before ordering.
- Latching relay loses no state when unpowered, but its state at first power-up is undefined; boot firmware forces bypass.
