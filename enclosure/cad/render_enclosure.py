#!/usr/bin/env python3
"""
Blender 4.3.2 photorealistic studio renderer for esp-pedal 3D-printable enclosure (v2 - calibrated exposure).
Generates 4 high-res presentation renders in /workspace/esp-pedal/media/enclosure/:
  1. enclosure_hero_assembled.png
  2. enclosure_exploded.png
  3. enclosure_internal_fit.png
  4. enclosure_print_plate.png
"""

import json
import math
from pathlib import Path

import bpy
from mathutils import Vector

ROOT = Path("/workspace/esp-pedal")
STL_DIR = ROOT / "enclosure/stl"
OUT_DIR = ROOT / "media/enclosure"
SUMMARY_PATH = ROOT / "enclosure/cad/enclosure_summary.json"
LCD_TEX_PATH = ROOT / "media/lcd_apps_src/flat_optical_vibe_rev2_640x172.png"
PCB_TEX_PATH = ROOT / "media/pcb/pcb_top.png"

with open(SUMMARY_PATH, "r", encoding="utf-8") as f:
    SUM = json.load(f)

SCALE = 0.001  # mm -> meters


def mm(v):
    return v * SCALE


def mm3(x, y, z):
    return Vector((x * SCALE, y * SCALE, z * SCALE))


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def setup_render(samples=32, res_x=1400, res_y=920, exposure=-0.35):
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = samples
    scene.cycles.use_denoising = False
    scene.cycles.max_bounces = 8
    scene.cycles.diffuse_bounces = 4
    scene.cycles.glossy_bounces = 4
    scene.cycles.transmission_bounces = 6

    scene.render.resolution_x = res_x
    scene.render.resolution_y = res_y
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"

    scene.view_settings.view_transform = "AgX"
    try:
        scene.view_settings.look = "AgX - Medium High Contrast"
    except Exception:
        scene.view_settings.look = "None"
    scene.view_settings.exposure = exposure


def make_mat(name, base_color, roughness=0.4, metallic=0.0, coat=0.0,
             emission_color=None, emission_strength=0.0, transmission=0.0, alpha=1.0):
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = (*base_color, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    if "Coat Weight" in bsdf.inputs:
        bsdf.inputs["Coat Weight"].default_value = coat
    if "Transmission Weight" in bsdf.inputs:
        bsdf.inputs["Transmission Weight"].default_value = transmission
    if alpha < 1.0:
        bsdf.inputs["Alpha"].default_value = alpha
    if emission_color is not None and emission_strength > 0:
        bsdf.inputs["Emission Color"].default_value = (*emission_color, 1.0)
        bsdf.inputs["Emission Strength"].default_value = emission_strength
    return mat


def make_textured_mat(name, img_path, roughness=0.2, emission_strength=0.0):
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes.get("Principled BSDF")
    tex = nt.nodes.new("ShaderNodeTexImage")
    img = bpy.data.images.load(str(img_path))
    tex.image = img
    nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    bsdf.inputs["Roughness"].default_value = roughness
    if emission_strength > 0:
        nt.links.new(tex.outputs["Color"], bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = emission_strength
    return mat


def make_grid_pei_mat(name="PEI_Bed"):
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes.get("Principled BSDF")

    tex_coord = nt.nodes.new("ShaderNodeTexCoord")
    brick = nt.nodes.new("ShaderNodeTexBrick")
    brick.offset = 0.0
    brick.inputs["Scale"].default_value = 22.0
    brick.inputs["Mortar Size"].default_value = 0.018
    brick.inputs["Mortar Smooth"].default_value = 0.0
    brick.inputs["Brick Width"].default_value = 1.0
    brick.inputs["Row Height"].default_value = 1.0
    brick.inputs["Color1"].default_value = (0.04, 0.045, 0.055, 1.0)
    brick.inputs["Color2"].default_value = (0.04, 0.045, 0.055, 1.0)
    brick.inputs["Mortar"].default_value = (0.22, 0.25, 0.30, 1.0)

    nt.links.new(tex_coord.outputs["UV"], brick.inputs["Vector"])
    nt.links.new(brick.outputs["Color"], bsdf.inputs["Base Color"])
    bsdf.inputs["Roughness"].default_value = 0.58
    bsdf.inputs["Metallic"].default_value = 0.12
    return mat


def create_materials():
    return {
        "shell_gray": make_mat("RetroModern_Gray", (0.52, 0.51, 0.48), roughness=0.46, coat=0.05),
        "shell_ghost": make_mat("RetroModern_Ghost", (0.28, 0.34, 0.42), roughness=0.25, alpha=0.16),
        "lid_dark": make_mat("Lid_Charcoal", (0.08, 0.085, 0.095), roughness=0.52),
        "bezel_black": make_mat("Bezel_Black", (0.015, 0.016, 0.018), roughness=0.18, coat=0.30),
        "orange": make_mat("RetroModern_Orange", (0.85, 0.19, 0.015), roughness=0.34, coat=0.10),
        "cream": make_mat("RetroModern_Cream", (0.76, 0.72, 0.64), roughness=0.38, coat=0.06),
        "charcoal": make_mat("RetroModern_Charcoal", (0.05, 0.052, 0.058), roughness=0.34, coat=0.08),
        "diffuser": make_mat("LED_Diffuser", (0.88, 0.90, 0.95), roughness=0.26, transmission=0.50),
        "steel": make_mat("Brushed_Steel", (0.68, 0.70, 0.73), roughness=0.24, metallic=0.95),
        "chrome": make_mat("Chrome", (0.84, 0.85, 0.88), roughness=0.10, metallic=1.0),
        "pcb_green": make_mat("PCB_MatteGreen", (0.02, 0.14, 0.06), roughness=0.42),
        "pcb_top": make_textured_mat("PCB_TopTex", PCB_TEX_PATH, roughness=0.38),
        "lcd_screen": make_textured_mat("LCD_Screen", LCD_TEX_PATH, roughness=0.06, emission_strength=1.15),
        "lipo_silver": make_mat("LiPo_Pouch", (0.58, 0.60, 0.64), roughness=0.26, metallic=0.88),
        "kapton": make_mat("Kapton_Amber", (0.68, 0.34, 0.01), roughness=0.22, coat=0.45),
        "plastic_blk": make_mat("Black_Connector", (0.03, 0.032, 0.036), roughness=0.42),
        "brass": make_mat("Brass", (0.78, 0.56, 0.14), roughness=0.26, metallic=0.94),
        "studio_dark": make_mat("Studio_Dark", (0.045, 0.048, 0.055), roughness=0.78),
        "studio_mid": make_mat("Studio_Mid", (0.14, 0.15, 0.17), roughness=0.80),
        "pei_bed": make_grid_pei_mat("PEI_Bed"),
    }


def import_stl(name, mat, scale=SCALE):
    path = STL_DIR / f"{name}.stl"
    bpy.ops.wm.stl_import(filepath=str(path), global_scale=scale)
    obj = bpy.context.active_object
    obj.name = name
    obj.data.materials.clear()
    obj.data.materials.append(mat)
    bpy.ops.object.shade_flat()
    return obj


def add_box(name, size_mm, loc_mm, mat):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=mm3(*loc_mm))
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = (mm(size_mm[0]), mm(size_mm[1]), mm(size_mm[2]))
    bpy.ops.object.transform_apply(scale=True)
    obj.data.materials.append(mat)
    return obj


def add_cyl(name, r_mm, h_mm, loc_mm, mat, rot=(0, 0, 0), verts=36):
    bpy.ops.mesh.primitive_cylinder_add(
        vertices=verts, radius=mm(r_mm), depth=mm(h_mm),
        location=mm3(*loc_mm), rotation=rot
    )
    obj = bpy.context.active_object
    obj.name = name
    obj.data.materials.append(mat)
    return obj


def add_textured_plane(name, w_mm, h_mm, loc_mm, mat):
    bpy.ops.mesh.primitive_plane_add(size=1.0, location=mm3(*loc_mm))
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = (mm(w_mm), mm(h_mm), 1.0)
    bpy.ops.object.transform_apply(scale=True)
    obj.data.materials.append(mat)
    return obj


def add_footswitch(idx, x, y, z_panel, mats, z_offset=0.0):
    z0 = z_panel + z_offset
    objs = []
    objs.append(add_box(f"FS_body_{idx}", (16.5, 16.5, 18.0), (x, y, z0 - 11.0), mats["plastic_blk"]))
    objs.append(add_cyl(f"FS_bush_{idx}", 5.9, 6.0, (x, y, z0 + 2.0), mats["steel"]))
    objs.append(add_cyl(f"FS_wash_{idx}", 8.6, 1.2, (x, y, z0 + 0.6), mats["chrome"]))
    objs.append(add_cyl(f"FS_nut_{idx}", 8.2, 3.0, (x, y, z0 + 2.6), mats["steel"], verts=6))
    objs.append(add_cyl(f"FS_shaft_{idx}", 4.6, 6.0, (x, y, z0 + 6.5), mats["chrome"]))
    objs.append(add_cyl(f"FS_cap_{idx}", 5.2, 4.5, (x, y, z0 + 10.5), mats["steel"]))
    return objs


def add_rear_jacks(mats, z_offset=0.0):
    io = SUM["coords_cad"]["io_x"]
    y_wall = SUM["enc_y_max"]
    z_pcb = SUM["z_stack"]["pcb_top"] + z_offset
    objs = []
    for label, x in [("OUT", io["out"]), ("IN", io["in"])]:
        objs.append(add_cyl(f"Jack_{label}_nut", 6.8, 3.2, (x, y_wall + 1.6, 25.0 + z_offset),
                            mats["chrome"], rot=(math.pi / 2, 0, 0), verts=6))
        objs.append(add_cyl(f"Jack_{label}_sleeve", 4.8, 4.0, (x, y_wall + 3.2, 25.0 + z_offset),
                            mats["steel"], rot=(math.pi / 2, 0, 0)))
        objs.append(add_box(f"Jack_{label}_body", (14.0, 18.0, 14.0), (x, y_wall - 11.0, 25.0 + z_offset),
                            mats["plastic_blk"]))
    # J1 9V DC barrel jack (11.0 mm tall above PCB!)
    objs.append(add_box("J1_9V_Body", (9.0, 14.4, 11.0), (io["9v"], 46.0 - 7.2, z_pcb + 5.5),
                        mats["plastic_blk"]))
    objs.append(add_cyl("J1_9V_Pin", 1.1, 8.0, (io["9v"], 43.0, z_pcb + 6.0),
                        mats["chrome"], rot=(math.pi / 2, 0, 0)))
    # J2 USB-C port
    objs.append(add_box("J2_USBC_Shell", (9.0, 7.4, 3.2), (io["usbc"], 46.0 - 3.7, z_pcb + 1.6),
                        mats["steel"]))
    return objs


def add_pcb_and_internals(mats, z_pcb_off=0.0, z_lcd_off=0.0, z_lipo_off=0.0, include_jacks=True):
    z_pcb_bot = SUM["z_stack"]["pcb_bot"] + z_pcb_off
    z_pcb_top = SUM["z_stack"]["pcb_top"] + z_pcb_off
    objs = []

    objs.append(add_box("PCB_Board", (140.0, 92.0, 1.6), (0.0, 0.0, (z_pcb_bot + z_pcb_top) / 2.0), mats["pcb_green"]))
    objs.append(add_textured_plane("PCB_TopFace", 140.0, 92.0, (0.0, 0.0, z_pcb_top + 0.06), mats["pcb_top"]))

    for i, (px, py) in enumerate(SUM["coords_cad"]["pots"]):
        objs.append(add_box(f"Pot_Body_{i}", (9.5, 9.5, 7.0), (px, py, z_pcb_top + 3.5), mats["pcb_green"]))
        objs.append(add_cyl(f"Pot_Shaft_{i}", 3.0, 22.0, (px, py, z_pcb_top + 15.0), mats["steel"]))

    n_leds = len(SUM["coords_cad"]["leds"])
    led_colors = []
    for _i in range(n_leds):
        t = _i / max(1, n_leds - 1)
        if t < 0.55:
            led_colors.append((0.05 + 0.15*t, 0.95, 0.22 + 0.25*t))
        elif t < 0.80:
            u = (t - 0.55) / 0.25
            led_colors.append((0.15 + 0.82*u, 0.95 - 0.10*u, 0.15*(1-u)))
        else:
            u = (t - 0.80) / 0.20
            led_colors.append((0.98, 0.75*(1-u) + 0.10*u, 0.04))
    for i, ((lx, ly), col) in enumerate(zip(SUM["coords_cad"]["leds"], led_colors)):
        lmat = make_mat(f"LED_Glow_{i}", col, roughness=0.2, emission_color=col, emission_strength=3.5)
        objs.append(add_box(f"LED_Chip_{i}", (2.0, 2.0, 1.0), (lx, ly, z_pcb_top + 0.7), lmat))

    # 2.8" LCD module (86 x 50 mm, underside at Z_LCD_BOT = 28.5 mm!)
    lcx, lcy = SUM["coords_cad"]["lcd_center"]
    z_lcd_bot = SUM["z_stack"]["lcd_bot"] + z_lcd_off
    objs.append(add_box("LCD_PCB", (96.0, 30.0, 1.6), (lcx, lcy, z_lcd_bot + 0.8), mats["bezel_black"]))
    objs.append(add_box("LCD_GlassFrame", (92.0, 27.0, 3.0), (lcx, lcy, z_lcd_bot + 3.2), mats["bezel_black"]))
    objs.append(add_textured_plane("LCD_Active", 84.0, 22.6, (lcx, lcy, z_lcd_bot + 4.9), mats["lcd_screen"]))

    # 1S LiPo battery pouch (50 x 35 x 8 mm)
    z_lipo_ctr = SUM["z_stack"]["lid_top"] + 4.0 + z_lipo_off
    objs.append(add_box("LiPo_Cell", (49.5, 34.5, 7.6), (0.0, -4.0, z_lipo_ctr), mats["lipo_silver"]))
    objs.append(add_box("LiPo_Kapton", (6.0, 34.6, 7.7), (22.5, -4.0, z_lipo_ctr), mats["kapton"]))

    if include_jacks:
        objs.extend(add_rear_jacks(mats, z_offset=z_pcb_off))

    return objs


def point_at(obj, target):
    direction = target - obj.location
    obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


def add_studio_lights(bg_color=(0.03, 0.033, 0.04), bg_strength=0.35, key_e=4.8, fill_e=1.8, rim_e=3.4):
    world = bpy.data.worlds.new("StudioWorld")
    bpy.context.scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    bg.inputs["Color"].default_value = (*bg_color, 1.0)
    bg.inputs["Strength"].default_value = bg_strength

    # Calibrated key softbox (raking angle so debossed text & chamfers catch crisp shadows!)
    bpy.ops.object.light_add(type="AREA", location=(0.38, -0.34, 0.34))
    key = bpy.context.active_object
    key.data.energy = key_e
    key.data.size = 0.28
    key.data.color = (1.0, 0.96, 0.91)
    point_at(key, Vector((0, -0.01, 0.02)))

    # Subtle cool fill
    bpy.ops.object.light_add(type="AREA", location=(-0.44, -0.18, 0.26))
    fill = bpy.context.active_object
    fill.data.energy = fill_e
    fill.data.size = 0.45
    fill.data.color = (0.85, 0.92, 1.0)
    point_at(fill, Vector((0, -0.01, 0.02)))

    # Rim light from rear-top
    bpy.ops.object.light_add(type="AREA", location=(-0.05, 0.42, 0.28))
    rim = bpy.context.active_object
    rim.data.energy = rim_e
    rim.data.size = 0.32
    rim.data.color = (1.0, 0.99, 0.96)
    point_at(rim, Vector((0, 0.0, 0.02)))


def setup_camera(loc, target, lens=55.0):
    bpy.ops.object.camera_add(location=loc)
    cam = bpy.context.active_object
    cam.data.lens = lens
    point_at(cam, Vector(target))
    bpy.context.scene.camera = cam
    return cam


def add_backdrop(mat, z_mm=0.0):
    bpy.ops.mesh.primitive_plane_add(size=3.0, location=(0, 0, mm(z_mm)))
    floor = bpy.context.active_object
    floor.data.materials.append(mat)
    return floor


# ---------------------------------------------------------------------------
# RENDER 1: Hero Assembled Compact Stompbox
# ---------------------------------------------------------------------------
def render_hero():
    print("Rendering 1/4: enclosure_hero_assembled.png ...")
    clear_scene()
    setup_render(samples=36, res_x=1400, res_y=920, exposure=-0.30)
    mats = create_materials()
    add_studio_lights(bg_color=(0.025, 0.028, 0.034), bg_strength=0.35, key_e=4.8, fill_e=1.8, rim_e=3.6)
    add_backdrop(mats["studio_dark"], z_mm=0.0)

    import_stl("top_shell", mats["shell_gray"])
    import_stl("bottom_lid", mats["lid_dark"])
    import_stl("led_diffuser", mats["diffuser"])
    import_stl("btn_led_mode_cap", mats["orange"])

    knob_mats = [mats["cream"], mats["orange"], mats["charcoal"]]
    for i, ((px, py), km) in enumerate(zip(SUM["coords_cad"]["pots"], knob_mats)):
        k = import_stl("knob_fluted", km)
        k.name = f"knob_{i+1}"
        k.location = mm3(px, py, 39.0)
        k.rotation_euler = (0, 0, math.radians([-25, 10, 35][i]))

    # Glossy black retro-modern LCD bezel inset + glowing Tape Echo UI screen
    lcx, lcy = SUM["coords_cad"]["lcd_center"]
    add_box("LCD_BezelPlate", (95.5, 29.5, 0.35), (lcx, lcy, 37.86), mats["bezel_black"])
    add_textured_plane("LCD_ScreenTop", 84.0, 22.6, (lcx, lcy, 38.08), mats["lcd_screen"])

    # Glowing 8-LED bar
    n_leds = len(SUM["coords_cad"]["leds"])
    led_colors = []
    for _i in range(n_leds):
        t = _i / max(1, n_leds - 1)
        if t < 0.55:
            led_colors.append((0.05 + 0.15*t, 0.95, 0.22 + 0.25*t))
        elif t < 0.80:
            u = (t - 0.55) / 0.25
            led_colors.append((0.15 + 0.82*u, 0.95 - 0.10*u, 0.15*(1-u)))
        else:
            u = (t - 0.80) / 0.20
            led_colors.append((0.98, 0.75*(1-u) + 0.10*u, 0.04))
    for i, ((lx, ly), col) in enumerate(zip(SUM["coords_cad"]["leds"], led_colors)):
        lmat = make_mat(f"LED_Lens_{i}", col, roughness=0.2, emission_color=col, emission_strength=3.8)
        add_box(f"LED_Top_{i}", (2.8, 2.6, 0.3), (lx, ly, 38.02), lmat)

    for i, (fx, fy) in enumerate(SUM["coords_cad"]["footswitches"]):
        add_footswitch(i, fx, fy, 38.0, mats)

    add_rear_jacks(mats)

    setup_camera(loc=(0.14, -0.25, 0.23), target=(0.0, -0.012, 0.022), lens=62.0)
    bpy.context.scene.render.filepath = str(OUT_DIR / "enclosure_hero_assembled.png")
    bpy.ops.render.render(write_still=True)


# ---------------------------------------------------------------------------
# RENDER 2: Exploded Assembly View (Crisp Layer Separation)
# ---------------------------------------------------------------------------
def render_exploded():
    print("Rendering 2/4: enclosure_exploded.png ...")
    clear_scene()
    setup_render(samples=64, res_x=1600, res_y=1200, exposure=-0.30)
    mats = create_materials()
    add_studio_lights(bg_color=(0.07, 0.075, 0.085), bg_strength=0.45, key_e=5.2, fill_e=2.2, rim_e=3.8)
    add_backdrop(mats["studio_mid"], z_mm=-85.0)

    # Clean vertical stack offsets (mm) — every single layer clearly visible!
    Z_LID = -80.0
    Z_LIPO = -54.0
    Z_PCB = -24.0
    Z_LCD = +18.0
    Z_DIFF = +46.0
    Z_TOP = +90.0
    Z_KNOBS = +148.0

    lid = import_stl("bottom_lid", mats["lid_dark"])
    lid.location = mm3(0, 0, Z_LID)

    add_pcb_and_internals(mats, z_pcb_off=Z_PCB, z_lcd_off=Z_LCD, z_lipo_off=Z_LIPO)

    diff = import_stl("led_diffuser", mats["diffuser"])
    diff.location = mm3(0, 0, Z_DIFF)

    top = import_stl("top_shell", mats["shell_gray"])
    top.location = mm3(0, 0, Z_TOP)

    btn = import_stl("btn_led_mode_cap", mats["orange"])
    btn.location = mm3(0, 0, Z_TOP + 26.0)

    knob_mats = [mats["cream"], mats["orange"], mats["charcoal"]]
    for i, ((px, py), km) in enumerate(zip(SUM["coords_cad"]["pots"], knob_mats)):
        k = import_stl("knob_fluted", km)
        k.location = mm3(px, py, Z_KNOBS)

    for i, (fx, fy) in enumerate(SUM["coords_cad"]["footswitches"]):
        add_footswitch(i, fx, fy, 38.0, mats, z_offset=Z_TOP + 24.0)

    setup_camera(loc=(0.38, -0.46, 0.28), target=(0.0, -0.01, 0.042), lens=46.0)
    bpy.context.scene.render.filepath = str(OUT_DIR / "enclosure_exploded.png")
    bpy.ops.render.render(write_still=True)


# ---------------------------------------------------------------------------
# RENDER 3: Internal Fit & LCD-over-J1 Clearance Proof
# ---------------------------------------------------------------------------
def render_internal_fit():
    print("Rendering 3/4: enclosure_internal_fit.png ...")
    clear_scene()
    setup_render(samples=32, res_x=1400, res_y=920, exposure=-0.25)
    mats = create_materials()
    add_studio_lights(bg_color=(0.04, 0.045, 0.055), bg_strength=0.45, key_e=5.0, fill_e=2.2, rim_e=3.6)
    add_backdrop(mats["studio_dark"], z_mm=-2.0)

    # Dark-tinted ghost top_shell so internal clearance is crystal clear
    import_stl("top_shell", mats["shell_ghost"])

    # Solid internals in exact assembled positions
    add_pcb_and_internals(mats, z_pcb_off=0.0, z_lcd_off=0.0, z_lipo_off=0.0, include_jacks=True)

    # Highlight the 4x M3 PCB standoffs in bright brass
    for i, (mx, my) in enumerate(SUM["coords_cad"]["mount_holes"]):
        add_cyl(f"Standoff_M3_{i}", 3.6, 19.0, (mx, my, 24.5), mats["brass"])

    # Highlight the 3x footswitches sitting cleanly in the front bay ahead of PCB
    for i, (fx, fy) in enumerate(SUM["coords_cad"]["footswitches"]):
        add_footswitch(i, fx, fy, 38.0, mats)

    # Rear-right-low angle looking straight across J1 9V jack & the 2.5 mm air gap under the LCD!
    setup_camera(loc=(0.23, 0.21, 0.095), target=(0.005, 0.01, 0.022), lens=56.0)
    bpy.context.scene.render.filepath = str(OUT_DIR / "enclosure_internal_fit.png")
    bpy.ops.render.render(write_still=True)


# ---------------------------------------------------------------------------
# RENDER 4: Print-Bed Layout (Two 220 x 220 mm PEI Plates, Zero-Support Flat)
# ---------------------------------------------------------------------------
def render_print_plate():
    print("Rendering 4/4: enclosure_print_plate.png ...")
    clear_scene()
    setup_render(samples=64, res_x=1600, res_y=1000, exposure=-0.30)
    mats = create_materials()
    add_studio_lights(bg_color=(0.03, 0.034, 0.042), bg_strength=0.40, key_e=5.2, fill_e=2.0, rim_e=3.5)
    add_backdrop(mats["studio_dark"], z_mm=-4.0)

    for cx, name in [(-122.0, "PEI_Plate_1"), (+122.0, "PEI_Plate_2")]:
        add_box(name + "_Base", (220.0, 220.0, 3.0), (cx, 0.0, -1.5), mats["charcoal"])
        add_textured_plane(name + "_Top", 220.0, 220.0, (cx, 0.0, 0.05), mats["pei_bed"])

    # Plate 1 (X: -232..-12, Y: -110..+110): top_shell upside-down flat on Z=38 face!
    top = import_stl("top_shell", mats["shell_gray"])
    top.rotation_euler = (math.pi, 0, 0)
    top.location = mm3(-122.0, +32.0, 38.0)

    # 3x knobs upside-down with generous spacing inside Plate 1
    knob_mats = [mats["cream"], mats["orange"], mats["charcoal"]]
    for i, km in enumerate(knob_mats):
        k = import_stl("knob_fluted", km)
        k.rotation_euler = (math.pi, 0, 0)
        k.location = mm3(-195.0 + i * 25.0, -78.0, 14.0)

    # Orange button cap upside-down inside Plate 1
    btn = import_stl("btn_led_mode_cap", mats["orange"])
    btn.rotation_euler = (math.pi, 0, 0)
    btn.location = mm3(-122.0 - 32.5 + 88.0, -78.0, 40.0)

    # led_diffuser lying flat cleanly inside Plate 1 (Y = -88..-68, X = -105..-33)
    diff = import_stl("led_diffuser", mats["diffuser"])
    diff.rotation_euler = (math.pi / 2, 0, 0)
    diff.location = mm3(-68.0, -62.0, 14.1)

    # Plate 2: bottom_lid flat on its Z=0 base!
    lid = import_stl("bottom_lid", mats["lid_dark"])
    lid.location = mm3(+122.0, +10.8, 0.0)

    setup_camera(loc=(0.0, -0.34, 0.44), target=(0.0, -0.01, 0.01), lens=44.0)
    bpy.context.scene.render.filepath = str(OUT_DIR / "enclosure_print_plate.png")
    bpy.ops.render.render(write_still=True)


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    render_hero()
    render_exploded()
    render_internal_fit()
    render_print_plate()
    print("ALL 4 RENDERS V2 COMPLETE!")


if __name__ == "__main__":
    main()
