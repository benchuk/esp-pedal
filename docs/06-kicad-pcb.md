# Phase 5B: 4-Layer KiCad PCB Layout & JLCPCB Fabrication Package

**Project:** `esp-pedal` (Rev B — Open-Source ESP32-S3 Digital Guitar Effects Pedal)
**Target Fab:** JLCPCB 4-Layer Standard Stackup (`JLC04161H-7628`, 1.6 mm FR4, ENIG/HASL)
**EDA Tool:** KiCad 9.0.2 (`pcbnew` + `kicad-cli`, forward-compatible with KiCad 10 on macOS)
**Board Dimensions:** `155.0 mm × 98.0 mm` with `3.0 mm` corner fillets

---

## 1. 4-Layer Stackup & JLCPCB Design Rules

| Layer | Name | Copper | Purpose |
|---|---|---:|---|
| 1 (Top) | `F.Cu` | 1 oz (35 µm) | All SMD & THT components, short local signal/analog traces, fine-pitch IC fanouts |
| 2 (Inner 1) | `In1.Cu` | 0.5 oz (17.5 µm) | **Solid unbroken `GND` reference plane** (cut out only under Wi-Fi antenna keepout) |
| 3 (Inner 2) | `In2.Cu` | 0.5 oz (17.5 µm) | **Zoned power planes:** `9V_A` (left analog), `3V3_A` (codec island), `5V_LED` (LED bar), `3V3_D` (digital/MCU) |
| 4 (Bottom) | `B.Cu` | 1 oz (35 µm) | Primary orthogonal routing highway (zero SMD pads on bottom for single-sided JLCPCB PCBA!) |

### Design Rules (`esp-pedal.kicad_pro`)
- **Min track width:** `0.15 mm` (JLCPCB 4-layer capability: `0.09 mm`; routed at `0.15 mm` fine-pitch fanouts, `0.16 mm` signals, `0.22 mm` power)
- **Min clearance:** `0.14 mm` (JLCPCB 4-layer capability: `0.127 mm` / 5 mil; satisfies `0.40 mm`-pitch `QFN-28` `ES8388` pad gap cleanly)
- **Standard vias:** `0.60 mm` pad / `0.30 mm` drill (JLCPCB 4-layer free-tier via; embedded `QFN-28`/`VQFN-16` thermal drills upgraded from `0.20 mm` to `0.30 mm` to avoid micro-drill surcharges)
- **Copper-to-edge clearance:** `0.30 mm` (`1.0 mm` routing keepout around perimeter)
- **Wi-Fi Antenna Keepout:** Strict 4-layer `RULE_AREA` (`F.Cu`, `In1.Cu`, `In2.Cu`, `B.Cu`) at `x ∈ [148.25, 155.0] mm, y ∈ [20.0, 64.0] mm` directly beneath the `ESP32-S3-WROOM-1-N16R8` PCB antenna.

---

## 2. Compact Industrial Floorplan & Low-Noise Audio Partitioning

1. **Top Edge I/O (`y ≈ 0–14 mm`):** `OUT 1/4"` (`J6`) and `IN 1/4"` (`J5`) headers on the top-left, `9V DC (-)` center-negative barrel jack (`J1`, `DC-005-A200`) top-center-right, and `USB-C` receptacle (`J2`) top-right.
2. **Analog Audio Zone (Left, `x = 6–56 mm, y = 14–52 mm`):** `HFD4/5-LSR` True Bypass latching relay (`K1`) directly beneath `IN`/`OUT`, `TL074HIDR` (`U11`) 9 V analog front-end & output buffer with `C2 = 22 pF` RF cap fix, and `ES8388` (`U10`) 24-bit codec straddling the analog/digital boundary.
3. **Power Management Zone (Center-Top, `x = 62–118 mm, y = 12–48 mm`):** 9 V reverse-polarity/TVS protection (`D1`, `L1`), `TPS562201` 5 V buck (`U1`/`L2`), `TLV61046A` 9 V boost (`U5`/`L3`), `BQ24074` LiPo charger (`U2`), `DW01A`/`FS8205A` protection (`U3`/`Q10`), `JST-PH` LiPo header (`J3`), `TPS61023` 5 V LED boost (`U7`/`L4`), and separate digital/analog LDOs (`U4`, `U6`) kept well away from the Hi-Z guitar input.
4. **Digital / MCU Zone (Right, `x = 122–155 mm`):** `ESP32-S3-WROOM-1-N16R8` (`U8`) rotated `-90°` so its PCB antenna sits flush with the right board edge, plus `RESET` (`SW1`), `BOOT` (`SW2`), and `UART0` debug header (`J4`).
5. **Front-Panel UI Zone (`F.Cu`, aligned for 3D-printed retro-modern enclosure):**
   - **2.8" Touchscreen Display:** Mounted on standoffs above the PCB, connected via 1×14 header `J7`. The `F.Fab` outline is the real 2.8" ILI9341 module size, `86.0 × 50.0 mm` landscape: `x ∈ [23.5, 109.5], y ∈ [3.0, 53.0]`, sitting above the LED bar (`y = 60.0`). In plan view this outline overlaps the 9V barrel jack `J1` (body approx. `x 85.2–96.9, y 0.3–16.3`), the `IN`/`OUT` headers and several top-side passives; that is acceptable only if the LCD standoffs hold the module underside **more than 12 mm** above the PCB (the `DC-005` jack body is about 11 mm tall). The enclosure design must confirm this clearance.
   - **8× `SK6812MINI-E` RGB LED Bar (`D9–D16`):** Evenly spaced horizontal row at `9.0 mm` pitch directly below the display, paired with dedicated hardware **`SW3` (`BTN_LED_MODE`)** tactile switch right beside the LED bar to toggle `LEVEL (post-FX) ↔ TUNER (pre-FX)`.
   - **3× 9 mm PCB-Mount Potentiometers (`RV1–RV3`):** Evenly spaced at `36.0 mm` pitch across the lower-middle panel.
   - **3× Stompbox Footswitch Headers (`J9`, `J8`, `J10`):** Evenly spaced at `42.0 mm` pitch along the bottom edge.

---

## 3. Exact Mechanical Coordinates (for FreeCAD / Blender Enclosure CAD)

Origin `(0.0, 0.0)` is the **top-left corner** of the PCB (`+X` right, `+Y` down, all units in **mm**).

| Feature | Designator | Center X (mm) | Center Y (mm) | Notes / Cutout Reference |
|---|---|---:|---:|---|
| Board Outline | `Edge.Cuts` | `0.0 .. 155.0` | `0.0 .. 98.0` | `3.0 mm` corner fillets |
| Mounting Hole TL | `H1` | `5.00` | `5.00` | M3 (`3.2 mm` drill) |
| Mounting Hole TR | `H2` | `150.00` | `5.00` | M3 (`3.2 mm` drill) |
| Mounting Hole BL | `H3` | `5.00` | `93.00` | M3 (`3.2 mm` drill) |
| Mounting Hole BR | `H4` | `150.00` | `93.00` | M3 (`3.2 mm` drill) |
| Top I/O — OUT 1/4" Header | `J6` | `16.00` | `7.00` | Panel-mount 1/4" TS jack above |
| Top I/O — IN 1/4" Header | `J5` | `32.00` | `7.00` | Panel-mount 1/4" TS jack above |
| Top I/O — 9V DC Barrel Jack | `J1` | `92.00` | `14.30` | Barrel opening at top edge `y = 0.3 mm` |
| Top I/O — USB-C Receptacle | `J2` | `114.00` | `4.30` | Port opening at top edge `y = 0.6 mm` |
| 2.8" LCD 1×14 Header | `J7` | `16.98 .. 50.00` | `51.00` | 14 pins at `2.54 mm` pitch; footprint origin `(50.0, 51.0)`, rotated `-90°` |
| 2.8" LCD module outline | `F.Fab` | `23.50 .. 109.50` | `3.00 .. 53.00` | `86.0 × 50.0 mm` landscape, on standoffs; needs > 12 mm standoff clearance over `J1` |
| RGB LED 1 (Leftmost) | `D9` | `34.00` | `60.00` | `SK6812MINI-E`, `9.0 mm` pitch |
| RGB LED 2 | `D10` | `43.00` | `60.00` | `9.0 mm` pitch |
| RGB LED 3 | `D11` | `52.00` | `60.00` | `9.0 mm` pitch |
| RGB LED 4 | `D12` | `61.00` | `60.00` | `9.0 mm` pitch |
| RGB LED 5 | `D13` | `70.00` | `60.00` | `9.0 mm` pitch |
| RGB LED 6 | `D14` | `79.00` | `60.00` | `9.0 mm` pitch |
| RGB LED 7 | `D15` | `88.00` | `60.00` | `9.0 mm` pitch |
| RGB LED 8 (Rightmost) | `D16` | `97.00` | `60.00` | `9.0 mm` pitch |
| LED Mode Button (`LEVEL/TUNER`) | `SW3` | `110.00` | `60.00` | Tactile cap cutout aligned with LED bar |
| Potentiometer 1 (Shaft Center) | `RV1` | `41.50` | `74.00` | Footprint origin `(34.0, 71.5)`; `36.0 mm` pitch |
| Potentiometer 2 (Shaft Center) | `RV2` | `77.50` | `74.00` | Footprint origin `(70.0, 71.5)`; `36.0 mm` pitch |
| Potentiometer 3 (Shaft Center) | `RV3` | `113.50` | `74.00` | Footprint origin `(106.0, 71.5)`; `36.0 mm` pitch |
| Footswitch Left Header | `J9` | `35.50` | `91.00` | `42.0 mm` pitch (`FS_LEFT`) |
| Footswitch Center Header | `J8` | `77.50` | `91.00` | `42.0 mm` pitch (`FS_BYPASS`, True Bypass) |
| Footswitch Right Header | `J10` | `119.50` | `91.00` | `42.0 mm` pitch (`FS_RIGHT`) |
| ESP32-S3 Module | `U8` | `141.50` | `42.00` | Rotated `-90°`; antenna keepout `x ∈ [148.25, 155.0]` |

---

## 4. `kicad-cli pcb drc` Verification Results

Command: `kicad-cli pcb drc --severity-all --schematic-parity --format json -o drc-report.json esp-pedal.kicad_pcb` (KiCad 9.0.2, run 2026-12-24 01:46 UTC+2)

- **DRC violations with error severity:** **`0`** (0 shorts, 0 clearance violations, 0 courtyard, drill, edge-clearance or keepout errors)
- **Unconnected items (counted as errors by DRC):** **`3`**. The board is **not fully routed yet**.
  1. `CDC_MCLK`: stub track on `F.Cu` ending at `(43.00, 35.80)` (from `U10` pad 1) ↔ `R39` pad 2 at `(49.825, 20.00)`. The `U10` pad 1 stub is boxed in by the `3V3_D` track at `x = 42.6` and the `I2C_SCL` track at `y = 34.2`.
  2. `I2C_SDA`: `U10` pad 27 at `(46.20, 35.0625)` ↔ `I2C_SDA` track on `F.Cu` at `(30.80, 49.40)`. The pad 27 stub ends at `(46.20, 34.20)`, blocked to the north by `I2C_SCL` (`y = 33.8`) and `3V3_D` (`y ≈ 33.4`), and on the sides by `I2C_SCL` and `GND` at 0.4 mm pitch.
  3. `VBUS`: `Q6` pad 3 at `(108.9375, 13.00)` ↔ `C7` pad 1 at `(99.05, 44.00)`. `C7` pad 1 is inside a closed pocket (about `x 91.45–101.0, y 39.2–45.2`); `VBAT` runs on `B.Cu` under `C7`, so a via in the pad is not possible.
- **DRC warnings:** **`40`**: 38 cosmetic `silk_overlap`, plus 2 `track_dangling`, which are the open `CDC_MCLK` and `I2C_SDA` stubs listed above. The dangling `USB_CONN_DN` via at `(115.4, 11.6)`, the duplicate co-located hole, and the 2 dangling `LCD_MOSI`/`LCD_SCLK` stub tracks on `B.Cu` at `J7` have been removed.
- **Schematic parity:** **`0` errors**, **`201` warnings**: 199 `footprint_symbol_mismatch` (the PCB footprint ID has no library nickname, e.g. `C_0805_2012Metric` vs `Capacitor_SMD:C_0805_2012Metric`; it is the same footprint) and 2 `net_conflict` on `J1` (barrel-jack sleeve/pin numbering differs between symbol and footprint). The previous report showed 0 parity items, but running it again with the unchanged backup schematics gives the same 201 warnings.
- **Finish in KiCad 10:** route the 3 airwires above with the interactive push-and-shove router. Each one needs a local rip-up and reroute of a neighbouring track (`3V3_D` / `I2C_SCL` near `U10`; the pocket walls around `C7`). Then re-run DRC and regenerate the outputs below. Do not order until unconnected = 0.

### Routing quality note
The auto-routed finishing tracks are grid paths on a 0.05 mm grid. Collinear pieces were merged, but many diagonal staircases remain: 6,194 track segments, about 2,770 of them shorter than 0.3 mm, and 312 short diagonal pieces. They are electrically valid (DRC clean), but they look stepped. Consider cleaning them up in KiCad 10 while finishing the 3 airwires.

### Resolved LCSC part numbers (`jlcpcb_bom.csv`, `parts.json`)
| Part | Designators | LCSC | Details |
|---|---|---|---|
| 1.1 nF C0G 0603 | `C42` | `C710889` | Murata GRM1885C1H112JA01D, 50 V ±5 %, extended |
| 1.2 nF C0G 0603 | `C45` | `C68659` | FH 0603CG122J500NT, 50 V ±5 %, extended (alt. `C97876` Murata) |
| 47 k 1 % 0603 | `R7, R11, R25, R27, R31` | `C25819` | UNI-ROYAL 0603WAF4702T5E, JLCPCB basic |
| 8.2 k 1 % 0603 | `R62` | `C25981` | UNI-ROYAL 0603WAF8201T5E, JLCPCB basic |

`rg TBD jlcpcb_bom.csv` returns no matches. The remaining empty LCSC fields in `parts.json` are DNP headers, mounting holes and THT pots.

### Process notes (finishing pass)
- Started from the pre-finishing backup (`hardware/kicad/backup-pre-ep7/`, kept).
- Connected the `GND` items: 4 `GND` vias in the `U10` exposed pad, a via-in-pad at `J2` A1 tied to shell `S1`, a `GND` via at `D15.2`, and `U4.2` routed to the plane.
- Routed `HBA_INV`, `LCD_MOSI`, `LCD_SCLK`, `LED_FB`, `RELAY_B`, `V9_PROT` and the second `I2C_SDA` gap with a custom grid A* router (`tools/gridroute.py`, `tools/finish_ep7.py`).
- Merged collinear segments with `tools/merge_tracks_sexpr.py`, a text-level merge that works around pcbnew `Remove` crashes. Removed the dangling USB via and LCD stubs with `tools/sxdel.py`.
- Working boards are in `hardware/kicad/work/`. `w6` is the merged base of the delivered board; `w7a` is a failed `VBUS` experiment and must not be used. A working board without its matching `.kicad_pro` next to it is checked against default rules and shows false clearance errors.

## 5. JLCPCB Fabrication Package Checklist

| Artifact | Path | Description |
|---|---|---|
| KiCad PCB | `/workspace/esp-pedal/hardware/kicad/esp-pedal.kicad_pcb` | 4-layer KiCad 9/10 PCB (229 footprints, filled planes) |
| KiCad Project Rules | `/workspace/esp-pedal/hardware/kicad/esp-pedal.kicad_pro` | JLCPCB 4-layer DRC rules (`0.15 mm` track, `0.14 mm` clr, `0.30/0.60 mm` via) |
| Gerber + Drill ZIP | `/workspace/esp-pedal/hardware/kicad/fab/esp-pedal-jlcpcb-gerbers.zip` | 14 files: 4 copper, 2 mask, 2 silk, 2 paste, `Edge.Cuts`, Excellon `.drl` + map |
| JLCPCB BOM | `/workspace/esp-pedal/hardware/kicad/jlcpcb_bom.csv` | All LCSC numbers filled (the 4 previously TBD parts are resolved) |
| JLCPCB CPL | `/workspace/esp-pedal/hardware/kicad/fab/jlcpcb_cpl.csv` | 213 top-side SMD parts (`Designator,Mid X,Mid Y,Layer,Rotation`) |
| DRC Reports | `/workspace/esp-pedal/hardware/kicad/drc-report.json` & `.rpt` | Full `kicad-cli pcb drc` machine & text reports |
| Mechanical Coords | `/workspace/esp-pedal/hardware/kicad/mech_coords.json` | Exact CAD coordinates for FreeCAD/Blender enclosure |
| Visual Renders | `/workspace/esp-pedal/media/pcb/pcb_top.png`, `pcb_bottom.png`, `pcb_3d_top.png` | 2D copper/silkscreen and 3D raytraced renders (3D uses the installed KiCad 3D component models) |
