#!/usr/bin/env python3
"""
Parametric B-Rep CAD generator for Ben's esp-pedal Rev 2.0 (compact retro-modern stompbox enclosure).
Reads exact Rev 2.0 PCB coordinates from /workspace/esp-pedal/hardware/kicad/mech_coords.json.
- Compact 158 x 122 x 38 mm enclosure around 140 x 92 mm 4-layer PCB
- 3.49" panoramic LCD (640x172, 84.0 x 22.6 mm active window, 96 x 30 mm bezel)
- Continuous 24-segment slim RGB LED bar (84.0 mm wide, matching LCD active width)
- Side-mounted SW3 (LED MODE) plunger button right of the LED bar
- 3 rotary pots directly below the LCD (labels rendered dynamically on LCD)
- 3 stompbox footswitches in reinforced front bay
Generates 5 watertight FDM-printable STL parts + multi-part STEP assembly + ZIP pack.
"""

import copy
import json
import math
import zipfile
from pathlib import Path

import trimesh
from build123d import (
    BuildPart,
    BuildSketch,
    Circle,
    Compound,
    FontStyle,
    Location,
    Locations,
    Mode,
    Plane,
    Rectangle,
    RectangleRounded,
    SlotOverall,
    Text,
    chamfer,
    export_step,
    export_stl,
    extrude,
)

# ---------------------------------------------------------------------------
# Paths
# ---------------------------------------------------------------------------
ROOT = Path("/workspace/esp-pedal")
MECH_JSON = ROOT / "hardware/kicad/mech_coords.json"
STL_DIR = ROOT / "enclosure/stl"
STEP_DIR = ROOT / "enclosure/step"
ZIP_PATH = ROOT / "enclosure/esp-pedal-3d-print-pack.zip"
STL_DIR.mkdir(parents=True, exist_ok=True)
STEP_DIR.mkdir(parents=True, exist_ok=True)

with open(MECH_JSON, "r", encoding="utf-8") as f:
    MECH = json.load(f)

PCB_W = MECH["board_mm"]["width"]          # 140.0
PCB_H = MECH["board_mm"]["height"]         # 92.0
PCB_R = MECH["board_mm"]["corner_radius"]  # 3.0


def pcb_to_cad(x_pcb: float, y_pcb: float) -> tuple[float, float]:
    """Convert KiCad top-left origin PCB coords to centered right-handed CAD coords.
    +X = right, +Y = rear/top I/O edge, -Y = front/footswitch edge.
    """
    return (x_pcb - PCB_W / 2.0, PCB_H / 2.0 - y_pcb)


# ---------------------------------------------------------------------------
# Master Enclosure Dimensions (mm) - Rev 2.0 Compact Stompbox
# ---------------------------------------------------------------------------
ENC_W = 158.0          # X: -79.0 .. +79.0 (clears 140 mm PCB + 4x lid bosses)
ENC_D = 122.0          # Y: -71.8 .. +50.2
ENC_Y_MAX = 50.2       # Rear outer wall (PCB rear edge at Y=+46.0, inner wall at +46.6)
ENC_Y_MIN = ENC_Y_MAX - ENC_D  # -71.8 (Front outer wall)
ENC_Y_CTR = (ENC_Y_MAX + ENC_Y_MIN) / 2.0  # -10.8
ENC_H = 38.0           # Z: 0.0 .. 38.0
CORNER_R = 4.0
WALL_T = 3.6           # Outer perimeter wall thickness
TOP_T = 4.0            # Top face wall thickness (Z = 34.0 .. 38.0)
LID_T = 3.0            # Bottom lid thickness (Z = 0.0 .. 3.0)
LID_LIP = 1.5          # Inner alignment lip step

# Vertical Z Stackup
Z_LID_TOP = LID_T            # 3.0
Z_PCB_BOT = 13.4             # 10.4 mm clear below PCB for 8.0 mm LiPo + THT pins
Z_PCB_TOP = 15.0             # 1.6 mm FR4 PCB
Z_J1_TOP = Z_PCB_TOP + 11.0  # 26.0 mm (9V DC barrel jack top)
Z_LCD_BOT = 28.5             # 13.5 mm above PCB top (2.5 mm clear over J1)
Z_LCD_PCB_TOP = 30.1         # 1.6 mm LCD module carrier/PCB
Z_LCD_GLASS_TOP = 33.8       # sits right below inner ceiling (34.0 mm)
Z_CEIL = ENC_H - TOP_T       # 34.0 mm

# Footswitch Y position (in dedicated front bay ahead of PCB Y=-46.0)
FS_Y_CAD = -57.0             # 11.0 mm clear ahead of PCB; 33.0 mm from pot centers

# Exact mapped coordinates
MOUNT_HOLES = [pcb_to_cad(v["x"], v["y"]) for v in MECH["mounting_holes"].values()]
POTS = [pcb_to_cad(v["x"], v["y"]) for v in MECH["pots_shaft_center"].values()]
LEDS = [pcb_to_cad(v["x"], v["y"]) for v in MECH["led_bar"].values()]
BTN_SW3 = pcb_to_cad(MECH["led_mode_btn"]["x"], MECH["led_mode_btn"]["y"])
FS_XS = [pcb_to_cad(v["x"], v["y"])[0] for v in MECH["footswitches"].values()]
FOOTSWITCHES = [(x, FS_Y_CAD) for x in FS_XS]

IO_OUT_X = pcb_to_cad(MECH["top_io"]["OUT (J6)"]["x"], 0)[0]
IO_IN_X = pcb_to_cad(MECH["top_io"]["IN (J5)"]["x"], 0)[0]
IO_9V_X = pcb_to_cad(MECH["top_io"]["9V_DC (J1)"]["x"], 0)[0]
IO_USBC_X = pcb_to_cad(MECH["top_io"]["USB_C (J2)"]["x"], 0)[0]

LCD_X_MIN, LCD_Y_MAX = pcb_to_cad(
    MECH["lcd_module_outline_F_Fab"]["x_min"],
    MECH["lcd_module_outline_F_Fab"]["y_min"],
)
LCD_X_MAX, LCD_Y_MIN = pcb_to_cad(
    MECH["lcd_module_outline_F_Fab"]["x_max"],
    MECH["lcd_module_outline_F_Fab"]["y_max"],
)
LCD_CX = (LCD_X_MIN + LCD_X_MAX) / 2.0  # -6.0
LCD_CY = (LCD_Y_MIN + LCD_Y_MAX) / 2.0  # +6.5
LCD_MOD_W = LCD_X_MAX - LCD_X_MIN       # 96.0
LCD_MOD_H = LCD_Y_MAX - LCD_Y_MIN       # 30.0
LCD_WIN_W = 84.0                        # 3.49" panoramic active viewing window
LCD_WIN_H = 22.6

# 24-LED bar geometry
LED_XS = [pt[0] for pt in LEDS]
LED_Y = LEDS[0][1]                      # +26.0
LED_CX = (min(LED_XS) + max(LED_XS)) / 2.0  # -6.0 (aligned with LCD_CX!)
LED_SPAN_W = (max(LED_XS) - min(LED_XS)) + 3.5  # 84.0 mm optical span

# 4x Lid screw boss locations (completely outside 140x92 PCB footprint!)
LID_BOSSES = [
    (-73.5, +43.5),
    (+73.5, +43.5),
    (-73.5, -64.5),
    (+73.5, -64.5),
]

# 4x LCD corner mounting bosses (3.5 mm inset from 96x30 module outline)
LCD_BOSSES = [
    (LCD_X_MIN + 3.5, LCD_Y_MAX - 3.5),
    (LCD_X_MAX - 3.5, LCD_Y_MAX - 3.5),
    (LCD_X_MIN + 3.5, LCD_Y_MIN + 3.5),
    (LCD_X_MAX - 3.5, LCD_Y_MIN + 3.5),
]


def build_top_shell():
    """Main stompbox upper shell (prints upside-down on Z=38.0 face with zero supports)."""
    with BuildPart() as p:
        # 1. Outer solid shell from Z = LID_T (3.0) to Z = ENC_H (38.0)
        with BuildSketch(Plane.XY.offset(Z_LID_TOP)):
            with Locations((0, ENC_Y_CTR)):
                RectangleRounded(ENC_W, ENC_D, CORNER_R)
        extrude(amount=ENC_H - Z_LID_TOP)

        # Subtle retro-modern top outer edge chamfer (0.8 mm)
        top_outer_edges = [e for e in p.edges() if abs(e.center().Z - ENC_H) < 0.05]
        chamfer(top_outer_edges, length=0.8)

        # 2. Hollow interior cavity from Z = LID_T (3.0) up to Z = Z_CEIL (34.0)
        with BuildSketch(Plane.XY.offset(Z_LID_TOP)):
            with Locations((0, ENC_Y_CTR)):
                RectangleRounded(
                    ENC_W - 2 * WALL_T,
                    ENC_D - 2 * WALL_T,
                    max(1.0, CORNER_R - WALL_T / 2.0),
                )
        extrude(amount=Z_CEIL - Z_LID_TOP, mode=Mode.SUBTRACT)

        # 3. Internal 4x M3 PCB standoffs (Z = 15.0 .. 34.0)
        with BuildSketch(Plane.XY.offset(Z_PCB_TOP)):
            with Locations(*MOUNT_HOLES):
                Circle(3.6)  # Ø 7.2 mm OD
        extrude(amount=Z_CEIL - Z_PCB_TOP)

        with BuildSketch(Plane.XY.offset(Z_PCB_TOP)):
            with Locations(*MOUNT_HOLES):
                Circle(1.5)  # M3 pilot / heat-set bore
        extrude(amount=9.0, mode=Mode.SUBTRACT)

        # 4. Internal 4x LCD corner mounting bosses (Z = 30.1 .. 34.0)
        with BuildSketch(Plane.XY.offset(Z_LCD_PCB_TOP)):
            with Locations(*LCD_BOSSES):
                Circle(2.8)
        extrude(amount=Z_CEIL - Z_LCD_PCB_TOP)

        with BuildSketch(Plane.XY.offset(Z_LCD_PCB_TOP)):
            with Locations(*LCD_BOSSES):
                Circle(1.25)  # M2.5 pilot
        extrude(amount=Z_CEIL - Z_LCD_PCB_TOP - 0.5, mode=Mode.SUBTRACT)

        # 5. Internal 4x M3 Lid screw bosses (Z = 3.0 .. 34.0)
        with BuildSketch(Plane.XY.offset(Z_LID_TOP)):
            with Locations(*LID_BOSSES):
                Circle(3.6)
        extrude(amount=Z_CEIL - Z_LID_TOP)

        with BuildSketch(Plane.XY.offset(Z_LID_TOP)):
            with Locations(*LID_BOSSES):
                Circle(1.5)
        extrude(amount=12.0, mode=Mode.SUBTRACT)

        # 6. Reinforced internal structural ribs around the 3 stompbox footswitches
        with BuildSketch(Plane.XY.offset(22.0)):
            with Locations((-24.0, -58.0), (+12.0, -58.0)):
                Rectangle(3.2, 20.0)
            # Transverse stiffening rib behind footswitches (Y = -47.8, clears PCB at -46.0)
            with Locations((0.0, -47.8)):
                Rectangle(ENC_W - 2 * WALL_T, 2.4)
        extrude(amount=Z_CEIL - 22.0)

        # 7. Front-face UI cutouts (through TOP_T: Z = 34.0 .. 38.0)
        # 7a. 3.49" panoramic LCD active viewing window (84.0 x 22.6 mm, R=1.2)
        with BuildSketch(Plane.XY.offset(Z_CEIL - 0.5)):
            with Locations((LCD_CX, LCD_CY)):
                RectangleRounded(LCD_WIN_W, LCD_WIN_H, 1.2)
        extrude(amount=TOP_T + 1.0, mode=Mode.SUBTRACT)

        # Subtle 0.6 mm retro-modern framing groove around the 96x30 panoramic LCD bezel
        with BuildSketch(Plane.XY.offset(ENC_H - 0.6)):
            with Locations((LCD_CX, LCD_CY)):
                RectangleRounded(LCD_MOD_W + 2.0, LCD_MOD_H + 2.0, 2.2)
                RectangleRounded(LCD_MOD_W - 0.4, LCD_MOD_H - 0.4, 1.4, mode=Mode.SUBTRACT)
        extrude(amount=0.8, mode=Mode.SUBTRACT)

        # 7b. Continuous slim 24-LED bar window (84.4 x 3.4 mm, matching LCD active width!)
        with BuildSketch(Plane.XY.offset(Z_CEIL - 0.5)):
            with Locations((LED_CX, LED_Y)):
                RectangleRounded(LED_SPAN_W + 0.4, 3.4, 0.8)
        extrude(amount=TOP_T + 1.0, mode=Mode.SUBTRACT)

        # 7c. SW3 (LED MODE) circular button hole (Ø 7.6 mm, right of LED bar)
        with BuildSketch(Plane.XY.offset(Z_CEIL - 0.5)):
            with Locations(BTN_SW3):
                Circle(3.8)
        extrude(amount=TOP_T + 1.0, mode=Mode.SUBTRACT)

        # 7d. 3x Potentiometer shaft holes (Ø 7.6 mm, directly below LCD)
        with BuildSketch(Plane.XY.offset(Z_CEIL - 0.5)):
            with Locations(*POTS):
                Circle(3.8)
        extrude(amount=TOP_T + 1.0, mode=Mode.SUBTRACT)

        # 7e. 3x Stompbox footswitch mounting holes (Ø 12.2 mm)
        with BuildSketch(Plane.XY.offset(Z_CEIL - 0.5)):
            with Locations(*FOOTSWITCHES):
                Circle(6.1)
        extrude(amount=TOP_T + 1.0, mode=Mode.SUBTRACT)

        # 8. Rear-wall (Y = +50.2) Top-Edge I/O cutouts
        rear_plane = Plane.XZ.offset(-ENC_Y_MAX)

        # 8a. OUT (J6) & IN (J5) 1/4" TS panel-mount jack holes (Ø 10.0 mm at Z = 25.0)
        with BuildSketch(rear_plane):
            with Locations((IO_OUT_X, 25.0), (IO_IN_X, 25.0)):
                Circle(5.0)
        extrude(amount=WALL_T + 2.0, mode=Mode.SUBTRACT)

        # 8b. 9V DC barrel jack (J1) cutout (10.6 x 12.0 mm, Z = 15.0 .. 27.0)
        with BuildSketch(rear_plane):
            with Locations((IO_9V_X, 21.0)):
                RectangleRounded(10.6, 12.0, 2.0)
        extrude(amount=WALL_T + 2.0, mode=Mode.SUBTRACT)

        with BuildSketch(rear_plane):
            with Locations((IO_9V_X, 21.0)):
                RectangleRounded(13.6, 14.4, 2.5)
        extrude(amount=1.4, mode=Mode.SUBTRACT)

        # 8c. USB-C (J2) stadium cutout (10.4 x 4.6 mm at Z = 16.6)
        with BuildSketch(rear_plane):
            with Locations((IO_USBC_X, 16.6)):
                SlotOverall(10.4, 4.6)
        extrude(amount=WALL_T + 2.0, mode=Mode.SUBTRACT)

        with BuildSketch(rear_plane):
            with Locations((IO_USBC_X, 16.6)):
                SlotOverall(14.0, 8.2)
        extrude(amount=1.6, mode=Mode.SUBTRACT)

        # 9. Crisp debossed top-face legends (0.5 mm deep — no fixed pot names; LCD labels them!)
        labels = [
            ("ESP-PEDAL", +55.5, +37.5, 5.2),
            ("OUT", IO_OUT_X, +45.5, 3.4),
            ("IN", IO_IN_X, +45.5, 3.4),
            ("9V", IO_9V_X, +45.5, 3.4),
            ("USB-C", IO_USBC_X, +45.5, 3.4),
            ("MODE", BTN_SW3[0] + 10.5, BTN_SW3[1], 3.0),
            ("PREV", FOOTSWITCHES[0][0], FOOTSWITCHES[0][1] + 10.0, 3.8),
            ("BYPASS", FOOTSWITCHES[1][0], FOOTSWITCHES[1][1] + 10.0, 3.8),
            ("NEXT", FOOTSWITCHES[2][0], FOOTSWITCHES[2][1] + 10.0, 3.8),
        ]
        with BuildSketch(Plane.XY.offset(ENC_H - 0.5)):
            for txt, lx, ly, sz in labels:
                with Locations((lx, ly)):
                    Text(txt, font_size=sz, font="DejaVu Sans", font_style=FontStyle.BOLD)
        extrude(amount=0.7, mode=Mode.SUBTRACT)

    return p.part


def build_bottom_lid():
    """Flat bottom plate with countersunk M3 holes, rubber-foot pockets, LiPo cradle & text."""
    with BuildPart() as p:
        # 1. Base plate (Z = 0.0 .. 3.0)
        with BuildSketch(Plane.XY):
            with Locations((0, ENC_Y_CTR)):
                RectangleRounded(ENC_W, ENC_D, CORNER_R)
        extrude(amount=LID_T)

        bot_edges = [e for e in p.edges() if abs(e.center().Z) < 0.05]
        chamfer(bot_edges, length=0.6)

        # 2. Inner perimeter alignment lip (Z = 3.0 .. 4.5)
        lip_w = ENC_W - 2 * WALL_T - 0.7
        lip_d = ENC_D - 2 * WALL_T - 0.7
        with BuildSketch(Plane.XY.offset(LID_T)):
            with Locations((0, ENC_Y_CTR)):
                RectangleRounded(lip_w, lip_d, max(1.0, CORNER_R - WALL_T / 2.0))
                RectangleRounded(lip_w - 3.6, lip_d - 3.6, 1.0, mode=Mode.SUBTRACT)
            with Locations(*LID_BOSSES):
                Circle(4.2, mode=Mode.SUBTRACT)
        extrude(amount=LID_LIP)

        # 3. 1S LiPo battery retention cradle (50 x 35 x 8 mm pocket -> 51.5 x 36.5 inner)
        lipo_cx, lipo_cy = 0.0, -4.0
        lipo_in_w, lipo_in_h = 51.5, 36.5
        cradle_t = 2.0
        with BuildSketch(Plane.XY.offset(LID_T)):
            with Locations((lipo_cx, lipo_cy)):
                RectangleRounded(lipo_in_w + 2 * cradle_t, lipo_in_h + 2 * cradle_t, 2.5)
                RectangleRounded(lipo_in_w, lipo_in_h, 1.2, mode=Mode.SUBTRACT)
            with Locations((lipo_cx + lipo_in_w / 2.0 + cradle_t / 2.0, lipo_cy)):
                Rectangle(cradle_t + 2.0, 12.0, mode=Mode.SUBTRACT)
        extrude(amount=8.0)

        # 4. 4x Countersunk M3 screw holes through lid
        with BuildSketch(Plane.XY):
            with Locations(*LID_BOSSES):
                Circle(1.7)
        extrude(amount=LID_T + 1.0, mode=Mode.SUBTRACT)

        with BuildSketch(Plane.XY):
            with Locations(*LID_BOSSES):
                Circle(3.2)
        extrude(amount=1.6, mode=Mode.SUBTRACT)

        # 5. 4x Recessed rubber-foot pockets (Ø 12.2 mm x 1.2 mm deep)
        foot_pts = [
            (-62.0, +36.0),
            (+62.0, +36.0),
            (-62.0, -54.0),
            (+62.0, -54.0),
        ]
        with BuildSketch(Plane.XY):
            with Locations(*foot_pts):
                Circle(6.1)
        extrude(amount=1.2, mode=Mode.SUBTRACT)

        # 6. Subtle debossed bottom legend on underside
        bot_text_plane = Plane.XY.rotated((180, 0, 0))
        with BuildSketch(bot_text_plane):
            with Locations((0.0, +4.0)):
                Text("ESP-PEDAL  |  2BITORNOT2BIT.COM", font_size=4.4, font="DejaVu Sans", font_style=FontStyle.BOLD)
            with Locations((0.0, +12.0)):
                Text("OPEN SOURCE HARDWARE  -  REV 2.0", font_size=3.2, font="DejaVu Sans")
        extrude(amount=-0.5, mode=Mode.SUBTRACT)

    return p.part


def build_led_diffuser():
    """Snap-in 24-segment slim translucent PLA LED bar light-pipe diffuser.
    Continuous 84.0 x 3.0 mm flush lens bar with 24 individual lower light-pipe chimneys
    reaching down over D9..D32 (WS2812B-2020 on 3.50 mm pitch).
    """
    with BuildPart() as p:
        # Backing carrier bar under the inner ceiling (Z = 32.0 .. 34.0)
        with BuildSketch(Plane.XY.offset(Z_CEIL - 2.0)):
            with Locations((LED_CX, LED_Y)):
                RectangleRounded(LED_SPAN_W + 4.0, 5.8, 1.0)
        extrude(amount=2.0)

        # Continuous flush top diffuser bar protruding into the 84.4 x 3.4 mm slot (Z = 34.0 .. 38.0)
        with BuildSketch(Plane.XY.offset(Z_CEIL)):
            with Locations((LED_CX, LED_Y)):
                RectangleRounded(LED_SPAN_W, 3.0, 0.6)
        extrude(amount=TOP_T)

        # 24x Individual light-pipe chimneys reaching down toward WS2812B-2020 LEDs (Z = 17.5 .. 32.0)
        with BuildSketch(Plane.XY.offset(17.5)):
            with Locations(*LEDS):
                RectangleRounded(2.6, 2.8, 0.4)
        extrude(amount=(Z_CEIL - 2.0) - 17.5)

    return p.part


def build_btn_cap():
    """Tactile retro-modern orange plunger cap for SW3 (LED MODE)."""
    bx, by = BTN_SW3
    with BuildPart() as p:
        with BuildSketch(Plane.XY.offset(32.0)):
            with Locations((bx, by)):
                Circle(3.5)
        extrude(amount=8.0)

        top_e = [e for e in p.edges() if abs(e.center().Z - 40.0) < 0.05]
        chamfer(top_e, length=0.6)

        with BuildSketch(Plane.XY.offset(31.8)):
            with Locations((bx, by)):
                Circle(5.3)
        extrude(amount=1.8)

        with BuildSketch(Plane.XY.offset(20.0)):
            with Locations((bx, by)):
                Circle(2.4)
        extrude(amount=11.8)

        with BuildSketch(Plane.XY.offset(20.0)):
            with Locations((bx, by)):
                Circle(1.85)
        extrude(amount=1.2, mode=Mode.SUBTRACT)

    return p.part


def build_knob():
    """compact retro-modern fluted rotary knob (Ø 15.0 mm x 14.0 mm tall, fits 6.0 mm D-shaft)."""
    knob_r = 7.5
    knob_h = 14.0
    n_flutes = 18

    with BuildPart() as p:
        with BuildSketch(Plane.XY):
            Circle(knob_r)
        extrude(amount=knob_h)

        top_e = [e for e in p.edges() if abs(e.center().Z - knob_h) < 0.05]
        chamfer(top_e, length=1.0)

        with BuildSketch(Plane.XY.offset(1.5)):
            for i in range(n_flutes):
                ang = 2.0 * math.pi * i / n_flutes
                fx = (knob_r + 0.35) * math.cos(ang)
                fy = (knob_r + 0.35) * math.sin(ang)
                with Locations((fx, fy)):
                    Circle(0.55)
        extrude(amount=knob_h - 3.0, mode=Mode.SUBTRACT)

        with BuildSketch(Plane.XY.offset(knob_h - 1.0)):
            with Locations((0, 3.6)):
                Rectangle(1.1, 6.8)
        extrude(amount=1.2, mode=Mode.SUBTRACT)

        with BuildSketch(Plane.XY):
            Circle(3.08)
            with Locations((0, 3.4)):
                Rectangle(7.0, 2.2, mode=Mode.SUBTRACT)
        extrude(amount=11.0, mode=Mode.SUBTRACT)

    return p.part


def validate_stl(path: Path) -> dict:
    mesh = trimesh.load(str(path), force="mesh")
    bbox = mesh.bounding_box.extents
    return {
        "file": path.name,
        "watertight": bool(mesh.is_watertight),
        "is_volume": bool(mesh.is_volume),
        "faces": int(len(mesh.faces)),
        "vertices": int(len(mesh.vertices)),
        "bbox_mm": [round(float(x), 2) for x in bbox],
        "volume_cm3": round(float(abs(mesh.volume)) / 1000.0, 2),
    }


def main():
    print("Building Rev 2.0 parametric B-Rep CAD parts...")
    top_shell = build_top_shell()
    bottom_lid = build_bottom_lid()
    led_diffuser = build_led_diffuser()
    btn_cap = build_btn_cap()
    knob = build_knob()

    parts = {
        "top_shell": top_shell,
        "bottom_lid": bottom_lid,
        "led_diffuser": led_diffuser,
        "btn_led_mode_cap": btn_cap,
        "knob_fluted": knob,
    }

    report = []
    for name, part in parts.items():
        stl_path = STL_DIR / f"{name}.stl"
        export_stl(part, str(stl_path), tolerance=0.05, angular_tolerance=0.1)
        info = validate_stl(stl_path)
        report.append(info)
        print(
            f"  [STL] {info['file']:22s} | watertight={info['watertight']} | "
            f"bbox={info['bbox_mm']} mm | vol={info['volume_cm3']} cm3 | faces={info['faces']}"
        )

    knob_instances = []
    for idx, (px, py) in enumerate(POTS, 1):
        k = copy.copy(knob).move(Location((px, py, ENC_H + 1.0)))
        k.label = f"knob_fluted_{idx}"
        knob_instances.append(k)
    top_shell.label = "top_shell"
    bottom_lid.label = "bottom_lid"
    led_diffuser.label = "led_diffuser"
    btn_cap.label = "btn_led_mode_cap"
    assembly = Compound(
        label="esp-pedal-enclosure-rev2",
        children=[top_shell, bottom_lid, led_diffuser, btn_cap, *knob_instances],
    )
    step_path = STEP_DIR / "esp-pedal-enclosure.step"
    export_step(assembly, str(step_path))
    print(f"  [STEP] {step_path} ({step_path.stat().st_size / 1024:.1f} KB)")

    lcd_over_pcb = Z_LCD_BOT - Z_PCB_TOP
    lcd_over_j1 = Z_LCD_BOT - Z_J1_TOP
    print("\nClearance check:")
    print(f"  Outer dimensions      : {ENC_W:.1f} x {ENC_D:.1f} x {ENC_H:.1f} mm")
    print(f"  LCD bottom over PCB   : {lcd_over_pcb:.1f} mm (req > 12.5 mm)")
    print(f"  LCD bottom over J1 9V : {lcd_over_j1:.1f} mm (J1 = 11.0 mm tall)")
    print(f"  LiPo pocket clearance : {Z_PCB_BOT - Z_LID_TOP:.1f} mm (holds 8.0 mm LiPo)")

    summary = {
        "revision": "Rev 2.0",
        "outer_mm": [ENC_W, ENC_D, ENC_H],
        "enc_y_min": ENC_Y_MIN,
        "enc_y_max": ENC_Y_MAX,
        "enc_y_ctr": ENC_Y_CTR,
        "z_stack": {
            "lid_top": Z_LID_TOP,
            "pcb_bot": Z_PCB_BOT,
            "pcb_top": Z_PCB_TOP,
            "j1_top": Z_J1_TOP,
            "lcd_bot": Z_LCD_BOT,
            "lcd_glass_top": Z_LCD_GLASS_TOP,
            "ceil": Z_CEIL,
            "top": ENC_H,
        },
        "clearances_mm": {
            "lcd_over_pcb": lcd_over_pcb,
            "lcd_over_j1": lcd_over_j1,
            "lipo_under_pcb": Z_PCB_BOT - Z_LID_TOP,
        },
        "coords_cad": {
            "mount_holes": MOUNT_HOLES,
            "pots": POTS,
            "leds": LEDS,
            "led_center": [LED_CX, LED_Y],
            "led_span_w": LED_SPAN_W,
            "btn_sw3": BTN_SW3,
            "footswitches": FOOTSWITCHES,
            "lcd_center": [LCD_CX, LCD_CY],
            "lcd_mod_size": [LCD_MOD_W, LCD_MOD_H],
            "lcd_win_size": [LCD_WIN_W, LCD_WIN_H],
            "io_x": {"out": IO_OUT_X, "in": IO_IN_X, "9v": IO_9V_X, "usbc": IO_USBC_X},
            "lid_bosses": LID_BOSSES,
        },
        "stls": report,
        "step_file": str(step_path),
    }
    with open(ROOT / "enclosure/cad/enclosure_summary.json", "w", encoding="utf-8") as f:
        json.dump(summary, f, indent=2)

    with zipfile.ZipFile(ZIP_PATH, "w", zipfile.ZIP_DEFLATED) as zf:
        for info in report:
            p_stl = STL_DIR / info["file"]
            zf.write(p_stl, f"stl/{info['file']}")
        zf.write(step_path, f"step/{step_path.name}")
    print(f"  [ZIP]  {ZIP_PATH} ({ZIP_PATH.stat().st_size / 1024:.1f} KB)")


if __name__ == "__main__":
    main()
