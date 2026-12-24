# esp-pedal — Phase 5A: KiCad Schematic and JLCPCB BOM

Status: **Schematic captured, ERC clean (0 errors)** — PCB layout not started.
Builds on [01-architecture.md](01-architecture.md) (rev B) and [03-analog-front-end.md](03-analog-front-end.md).

The schematic files were generated with KiCad 9.0 file format (`kicad-cli` 9.0.2 on the build box) and open directly in **KiCad 10** on macOS.

## 1. Project files

All files are in `hardware/kicad/`:

| File | Content |
|---|---|
| `esp-pedal.kicad_pro` | Project file (open this one) |
| `esp-pedal.kicad_sch` | Root sheet: hierarchy overview of the 5 sub-sheets |
| `01_power.kicad_sch` | Power: 9 V DC in, USB-C, LiPo charging/protection, rails |
| `02_mcu_esp32s3.kicad_sch` | ESP32-S3-WROOM-1-N16R8, USB, RESET/BOOT |
| `03_codec_es8388.kicad_sch` | ES8388 codec, I2S/I2C, analog supply filtering |
| `04_analog_afe_bypass.kicad_sch` | Analog front-end (TL074H, 9 V_A) + true-bypass relay |
| `05_ui_controls_leds.kicad_sch` | Touchscreen header, 3 pots, 3 footswitches, SW_LED_MODE, 8 RGB LEDs |
| `esp_pedal_custom.kicad_sym` + `sym-lib-table` | Project-local custom symbols (modules, codec, relay, connectors) |
| `parts.json` / `pin_nets.json` | Machine-readable part list and pin-to-net map |
| `jlcpcb_bom.csv` | JLCPCB-format BOM |
| `erc-report.rpt` / `erc-report.json` | ERC results (text and JSON) |
| `tools/` | Python generators (`design.py`, `assemble.py`, `spread.py`, `make_bom.py`, ...) |

Exports for the blog/video: `media/schematic/esp-pedal-schematic.pdf` (6 pages) and `media/schematic/sheet-1.png` ... `sheet-6.png` (150 dpi).

## 2. Sheet overview

The design is hierarchical. Sheets are connected by **global net labels** (one label per pin, "label-per-pin" style): any two pins carrying the same global label are on the same net, on any sheet.

| Page | Sheet | Main content |
|---|---|---|
| 1 | Root | Title, hierarchy blocks with a short description of each sheet |
| 2 | `01_power` | J1 9 V DC center-negative barrel jack (DC-005-A200), reverse-polarity P-FET (AO3401A), SMBJ12A TVS; TPS562201 buck 9 V -> 5 V; USB-C (J2) with ideal-diode ORing; BQ24074 power-path charger + DW01A / FS8205A (Q10) LiPo protection, J3 JST-PH LiPo (optional); TLV61046A boost for battery/USB mode; capacitance multiplier -> 9V_A; AP2112K-3.3 (3V3_D), ME6211C33 (3V3_A), TPS61023 (5V_LED) |
| 3 | `02_mcu_esp32s3` | ESP32-S3-WROOM-1-N16R8 (U8), decoupling, EN RC, RESET (SW1) / BOOT (SW2), USBLC6-2SC6 USB ESD, optional UART0 header J4 (DNP) |
| 4 | `03_codec_es8388` | ES8388 (U10) 24-bit / 48 kHz, 33 ohm I2S series damping, 4.7k I2C pull-ups, AVDD ferrite filter, VREF / ADCVREF / VMID decoupling |
| 5 | `04_analog_afe_bypass` | TL074HIDR (U11) on 9V_A: A = Hi-Z input buffer, B = Sallen-Key anti-alias LPF, C = reconstruction LPF + make-up gain, D = +4.5 V VREF buffer; BAV99 input clamps; K1 HFD4/5-LSR latching DPDT true-bypass relay with H-bridge driver; J5/J6 jack headers |
| 6 | `05_ui_controls_leds` | J7 2.8" IPS capacitive touchscreen header + backlight; RV1-RV3 10k pots -> ADC1; footswitch headers J8 (bypass), J9 (left), J10 (right) with pull-up + RC debounce + ESD; **SW3 SW_LED_MODE**; SN74AHCT1G125 level shifter + D9-D16 SK6812MINI-E RGB LEDs; H1-H4 M3 mounting holes |

## 3. Design decisions captured in the schematic

- **`SW_LED_MODE` (SW3) on GPIO48.** A dedicated push-button next to the LED bar toggles the LED bar between **LEVEL** (green/yellow/red output meter) and **TUNER** mode, independent of what the LCD app shows. The tuner and level meters run continuously in the background (tuner samples the dry input, level samples the output after the effects), so the switch only changes what the LEDs display. Electrically: SW3 to GND, 10k pull-up (R78), 1k + 100n RC debounce (R79, C57) and PESD3V3 ESD (D8); net `BTN_LED_MODE` goes to U8 pin 25 (GPIO48). GPIO48 is free: GPIO35-37 are reserved for the octal PSRAM and the strapping pins GPIO3/45/46 are left unused.
- **Input RF capacitor fix: `C40 = 22 pF` C0G** (LCSC C1653), from `INP` to GND. This is the schematic equivalent of **C2** in the Step 3 SPICE study, which used 100 pF and pulled the input impedance down to ~150-290 kohm at 5-10 kHz. Reducing it to 22 pF keeps the guitar's top end open while still shunting RF. (Note: `C2` in the KiCad reference designators is a 10u/25V power capacitor on sheet 01, not the RF capacitor.)
- **Q10 footprint** (FS8205A LiPo protection dual MOSFET): `Package_SO:TSSOP-8_3x3mm_P0.65mm`, the library that exists in KiCad.

## 4. ERC status

`kicad-cli sch erc --severity-all` on `esp-pedal.kicad_sch`:

| Severity | Count |
|---|---|
| Errors | **0** |
| Warnings | **11** |
| Total | 11 |

All 11 warnings are `lib_symbol_mismatch` ("Symbol doesn't match copy in library 'Transistor_BJT'") on the MMBT3904 / MMBT3906 transistors: Q4, Q5, Q8, Q9, Q14, Q15, Q18, Q19 (sheet 01_power) and Q20, Q21, Q24 (sheet 04). They are **cosmetic**: the embedded symbol copy differs slightly from the installed library version; pins, footprints and connectivity are unaffected. No other ERC category (pin conflicts, unconnected pins, power pins, footprint links, off-grid items) reports anything.

## 5. BOM summary (`jlcpcb_bom.csv`)

Columns: `Comment, Designator, Footprint, LCSC Part #, Qty, Populate`. PWR_FLAG symbols are excluded.

| Item | Count |
|---|---|
| Unique BOM lines | **77** |
| Total parts (all designators incl. 4 mounting holes) | **229** |
| Populated lines / parts (`Populate = Yes`) | 69 / 218 |
| DNP lines / parts | 8 / 11 |
| Lines with an LCSC number | 64 |
| Lines marked `TBD` (unverified LCSC) | 4 (8 parts) |

- **DNP:** off-board headers J5, J6 (1/4" jack wiring), J7 (LCD module), J8, J9, J10 (footswitch wiring), optional UART0 header J4, and mounting holes H1-H4. The 3 pots RV1-RV3 are kept as `Yes` (through-hole, no LCSC number; can be hand-soldered or panel-mounted).
- **TBD LCSC numbers** (to be confirmed in LCSC before ordering): C42 1.1 nF C0G, C45 1.2 nF C0G, R62 8.2k, and the 47k resistors R7, R11, R25, R27, R31.
- Parts per sheet: 01_power 97, 02_mcu 11, 03_codec 19, 04_analog 49, 05_ui 53.
- Nothing has been ordered.

## 6. Known cosmetic issues (to fix in the cleanup / PCB pass)

The connectivity is correct, but the drawing is dense in places because symbols keep their size while labels are placed per pin:

- On sheet 04 (analog), the note above the true-bypass relay K1 overlaps the vertical net labels of the relay driver (Q21-Q23 area), and several reference/value texts overlap nearby labels (e.g. the C40 "22 pF" value is drawn over the "2" pin number of R52, so it reads like "22p2").
- Similar small label/text overlaps exist on the other sub-sheets; the circuit is crammed into the upper part of the A2 sheets.

These are purely visual and do not affect ERC, the netlist or the BOM. A `tools/spread.py` pass (scales placement, enlarges labels) exists but has **not** been applied to the delivered sheets; it will be evaluated together with a manual tidy-up before the layout.

## 7. Opening the project in KiCad 10 on macOS

1. Copy the whole `hardware/kicad/` folder to the Mac (keep all files together, including `esp_pedal_custom.kicad_sym` and `sym-lib-table`).
2. Start KiCad 10 and choose **File > Open Project...**, then select `esp-pedal.kicad_pro`.
3. In the project manager double-click **Schematic Editor**. The root sheet opens; double-click a sheet block to enter a sub-sheet.
4. Optional checks: **Inspect > Electrical Rules Checker > Run ERC** (expect 0 errors, 11 library-mismatch warnings), and **File > Export > BOM** or use the supplied `jlcpcb_bom.csv`.
5. If KiCad asks to upgrade the file format when saving, that is normal (KiCad 10 can read KiCad 9 files). Work on a copy if you want to keep the generated files unchanged.

## 8. Next steps

- Confirm the 4 TBD LCSC numbers and decide on the cost-down options (TP4056, N8R8) before the PCB.
- Tidy the schematic drawing, then start the PCB layout (Phase 5B).
