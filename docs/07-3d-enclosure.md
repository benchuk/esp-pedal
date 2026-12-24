# Phase 6: 3D-Printable Compact Stompbox Enclosure

**Project:** `esp-pedal` (Rev B — Open-Source ESP32-S3 Digital Guitar Effects Pedal)  
**CAD Kernel:** Parametric Python B-Rep (`build123d` / OpenCASCADE) — `enclosure/cad/build_enclosure.py`  
**Mechanical Source of Truth:** `hardware/kicad/mech_coords.json` (aligned to `0.1 mm`)  
**Outer Dimensions:** **`176.0 mm (W) × 128.0 mm (D) × 38.0 mm (H)`** (`R = 4.0 mm` vertical corners, `0.8 mm` top chamfer)  
**Print Pack:** `enclosure/esp-pedal-3d-print-pack.zip` (5 watertight STLs + full multi-part STEP assembly)

---

## 1. Industrial Design & Renders

The enclosure uses a clean, boxy retro-modern silhouette with a flat matte top deck (which prints face-down directly onto a textured PEI sheet with **zero supports**), recessed LCD bezel groove, 8-channel RGB light-pipe diffuser bar, signature retro-modern orange tactile `MODE` button, 3 fluted rotary knobs (cream / orange / charcoal), and a reinforced front stomp bay for 3 heavy-duty metal footswitches.

| Render | File | Highlights |
|---|---|---|
| Hero Assembled | `media/enclosure/enclosure_hero_assembled.png` | Full 3/4 studio view with Tape Echo 2.8" LCD, glowing 8-LED bar, fluted knobs, and metal footswitches |
| Exploded Assembly | `media/enclosure/enclosure_exploded.png` | Full vertical stackup: `bottom_lid` → LiPo → `155×98 mm` PCB → 2.8" LCD → `led_diffuser` → `top_shell` → UI hardware |
| Internal Fit & Clearance | `media/enclosure/enclosure_internal_fit.png` | Ghosted CAD proof showing 4× M3 standoffs, `13.5 mm` LCD height clearing `J1` 9V jack by `2.5 mm`, and front footswitch bay |
| FDM Print-Bed Layout | `media/enclosure/enclosure_print_plate.png` | Zero-support flat orientation across two standard `220 × 220 mm` PEI build plates |

---

## 2. Exact Mechanical Alignment & Vertical Z-Stackup

All cutouts and internal mounting bosses are computed directly from `hardware/kicad/mech_coords.json` (`155.0 × 98.0 mm` PCB, `3.0 mm` corner fillets):

### Vertical Stackup (`Z = 0.0 mm` at bottom outer face → `Z = 38.0 mm` at top outer face)

| Zone / Component | Z Range (mm) | Height / Clearance | Engineering Note |
|---|---:|---:|---|
| `bottom_lid` base plate | `0.0 – 3.0` | `3.0 mm` | Includes `4× Ø 12.2 × 1.2 mm` rubber-foot pockets & countersunk M3 holes |
| 1S LiPo Battery Cradle | `3.0 – 11.0` | `8.0 mm` wall | Holds `50 × 35 × 8 mm` (1000–1500 mAh) 1S LiPo; `10.4 mm` total clearance under PCB |
| Main 4-Layer PCB (`esp-pedal`) | `13.4 – 15.0` | `1.6 mm` | Screws up into 4× internal M3 standoffs descending from `top_shell` ceiling |
| `J1` 9V DC Barrel Jack (on `F.Cu`) | `15.0 – 26.0` | `11.0 mm` | Rear cutout `10.6 × 12.0 mm` with `1.4 mm` outer plug recess |
| `J2` USB-C Port (on `F.Cu`) | `15.0 – 18.2` | `3.2 mm` | Rear stadium slot `10.4 × 4.6 mm` with `1.6 mm` outer cable-overmold recess |
| **Air Gap (LCD over `J1` 9V Jack)** | **`26.0 – 28.5`** | **`2.5 mm` clear** | **Zero collision!** LCD sits **`13.5 mm`** above PCB top (`> 12.5 mm` spec) |
| 2.8" ILI9341 Touchscreen LCD Module | `28.5 – 33.8` | `5.3 mm` | Mounted to 4× internal LCD bosses (`86 × 50 mm` module, `62 × 44 mm` active window) |
| `top_shell` Top Wall | `34.0 – 38.0` | `4.0 mm` | Rigid top deck + `3.2 mm` vertical & transverse internal ribs bracing all 3 footswitches |

### Key Cutout Coordinates (Mapped from `mech_coords.json`)
- **4× M3 PCB Mounting Standoffs:** `(5, 5)`, `(150, 5)`, `(5, 93)`, `(150, 93)` in PCB coordinates (`Ø 7.2 mm` OD, `Ø 3.0 mm` pilot bore)
- **Rear-Wall Top I/O (`Y_outer = +53.2 mm`):**
  - `OUT 1/4"` (`J6`, `x_pcb = 16.0`) & `IN 1/4"` (`J5`, `x_pcb = 32.0`): `Ø 10.0 mm` panel-mount TS jack holes at `Z = 25.0 mm`
  - `9V DC (-)` (`J1`, `x_pcb = 92.0`): `10.6 × 12.0 mm` rounded cutout + `13.6 × 14.4 × 1.4 mm` plug recess
  - `USB-C` (`J2`, `x_pcb = 114.0`): `10.4 × 4.6 mm` stadium cutout + `14.0 × 8.2 × 1.6 mm` overmold recess
- **Front UI Deck:**
  - **2.8" LCD Window:** `62.0 × 44.0 mm` (`R = 1.5 mm`) centered on module `x_pcb = 23.5..109.5, y_pcb = 3.0..53.0`, framed by a `0.6 mm` debossed retro-modern bezel groove
  - **8× `SK6812MINI-E` LED Bar (`D9–D16`, `y_pcb = 60.0, x_pcb = 34..97` @ `9.0 mm` pitch):** 8× `4.8 × 3.2 mm` slots paired with `led_diffuser.stl` light-pipe chimneys
  - **`SW3` (`BTN_LED_MODE`, `x_pcb = 110.0, y_pcb = 60.0`):** `Ø 7.6 mm` hole + guided plunger `btn_led_mode_cap.stl`
  - **3× Potentiometers (`RV1–RV3`, `x_pcb = 41.5, 77.5, 113.5, y_pcb = 74.0`):** `Ø 7.6 mm` shaft holes + 3× `knob_fluted.stl` (`6.0 mm` D/knurled shaft press fit)
  - **3× Stompbox Footswitches (`FS_LEFT / FS_BYPASS / FS_RIGHT`):** `Ø 12.2 mm` holes aligned to `x_pcb = 35.5, 77.5, 119.5` in the dedicated reinforced front stomp bay (`10.5 mm` ahead of the PCB front edge, `34.5 mm` clear of the knobs, `31.0 mm` internal depth)

---

## 3. Printable STL & STEP Part List (Verified Watertight)

All 5 STLs were validated with `trimesh` for watertightness, manifold volume, and exact bounding boxes:

| File | Qty | Watertight | Bounding Box (mm) | Volume (cm³) | Est. Filament (PLA+) | Suggested Color |
|---|---:|:---:|---|---:|---:|---|
| `enclosure/stl/top_shell.stl` | 1 | Yes | `176.0 × 128.0 × 35.0` | `154.79` | ~115 g | Warm Light Gray / Matte Charcoal |
| `enclosure/stl/bottom_lid.stl` | 1 | Yes | `176.0 × 128.0 × 11.0` | `70.67` | ~55 g | Matte Dark Charcoal / Black |
| `enclosure/stl/led_diffuser.stl` | 1 | Yes | `72.0 × 6.2 × 20.0` | `2.85` | ~3 g | Clear / Natural / Milky White PLA |
| `enclosure/stl/btn_led_mode_cap.stl` | 1 | Yes | `10.6 × 10.6 × 20.0` | `0.60` | ~1 g | retro-modern Bright Orange |
| `enclosure/stl/knob_fluted.stl` | 3 | Yes | `15.0 × 15.0 × 14.0` | `2.12` ea | ~8 g (×3) | Cream, Orange, Charcoal (1 each) |
| `enclosure/step/esp-pedal-enclosure.step` | — | B-Rep | Full Assembly | — | — | Editable CAD (FreeCAD / Fusion / KiCad) |

---

## 4. Recommended FDM Slicer Settings (Zero Supports!)

Designed for clean printing on any standard `220 × 220 mm` bed (Ender 3, Prusa MK4, Bambu A1 / P1S / X1C) across **2 plates** (Plate 1: `top_shell` + small accent parts; Plate 2: `bottom_lid`):

- **Material:** **PLA+** (eSUN / Sunlu / Bambu Matte PLA) or **PETG** (recommended for gig-bag heat resistance)
- **Nozzle / Layer Height:** `0.4 mm` nozzle, **`0.20 mm` layer height** (`0.12–0.16 mm` optional for knobs & button cap)
- **Walls / Perimeters:** **4 walls** (`1.6 mm` perimeter shell) for stomp-proof rigidity
- **Top / Bottom Layers:** 5 top / 5 bottom layers (`1.0 mm`)
- **Infill:** **25–30% Gyroid** (add a 40–50% modifier block across the front footswitch bay for extra foot-stomp strength)
- **Supports:** **NONE**
  - Print `top_shell.stl` **upside-down** (flat top face directly on textured PEI bed — debossed `0.5 mm` legends & `0.6 mm` bezel groove bridge cleanly with zero supports!)
  - Print `bottom_lid.stl` **flat on its bottom face** (countersunk holes & rubber-foot pockets bridge cleanly)
  - Print `led_diffuser.stl` **lying flat on its 6.2 mm side** with **100% infill / concentric** for maximum light piping
  - Print `btn_led_mode_cap.stl` and `knob_fluted.stl` (×3) **upside-down** (flat top face on bed)

---

## 5. Mechanical Hardware BOM

| Qty | Item | Purpose | Notes |
|---:|---|---|---|
| 4 | `M3 × 8 mm` countersunk machine screws (flat head) | Fasten `bottom_lid` to `top_shell` corner bosses | Self-tap directly into `Ø 3.0 mm` printed bore or use M3×5×4 brass heat-set inserts |
| 4 | `M3 × 6 mm` pan-head machine screws | Fasten `esp-pedal` PCB to internal standoffs | Direct thread or M3 heat-set inserts |
| 4 | `M2.5 × 5 mm` (or `M3 × 5 mm`) pan-head screws | Fasten 2.8" ILI9341 LCD module to 4× LCD bosses | Keeps LCD `13.5 mm` above PCB, `2.5 mm` clear of `J1` |
| 4 | `Ø 12 × 3 mm` adhesive silicone rubber feet | Press into `bottom_lid` corner pockets | Non-slip pedalboard grip |
| 3 | Heavy-duty SPST momentary stompbox footswitches (`Ø 12 mm` bushing) | `PREV`, `BYPASS`, `NEXT` | Wired with short 2-pin JST/pigtails to `J9`, `J8`, `J10` |
| 2 | Panel-mount `1/4"` mono TS jacks (`Ø 9.6 mm` bushing) | `OUT` (`J6`) and `IN` (`J5`) | Wired to `J6` / `J5` headers on PCB |
| 1 | `1000–1500 mAh` 1S 3.7 V LiPo (`≤ 50 × 35 × 8 mm`, JST-PH 2.0) | Rechargeable battery | Drops snugly into `bottom_lid` cradle |
