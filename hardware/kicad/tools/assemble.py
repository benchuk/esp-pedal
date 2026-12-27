"""Assemble the esp-pedal KiCad project: root sheet + 5 sub-sheets, project file, lib tables."""
import os, json, runpy
HERE = os.path.dirname(os.path.abspath(__file__))
g = runpy.run_path(os.path.join(HERE, 'design.py'))
globals().update(g)
exec(open(os.path.join(HERE, 'ui_part.py')).read())

subs = [s for s in sheets if s.name != 'root']
root = new_sheet('root', 'esp-pedal - Root: sheet hierarchy', 1, paper='A3')
root.text('esp-pedal  -  Open-Source ESP32-S3 Guitar Effects Pedal', 30, 30, 5.0, True)
root.text('KiCad schematic, Rev 2.2  |  2BitOrNot2Bit  |  sheets are linked by global net labels (label-per-pin)', 30, 40, 2.5)
info = {
 '01_power': ['9V DC center-negative input (J1), reverse-polarity P-FET, TVS', 'TPS562201 buck 9V->5V, USB-C, SS34 Schottky ORs',
              'BQ24074 power-path charger + DW01A/FS8205A, JST LiPo (optional)', 'TLV61046A boost (battery/USB mode), cap. multiplier -> 9V_A',
              'AP2112K-3.3 (3V3_D), ME6211C33 (3V3_A), TPS61023 (5V_LED)'],
 '02_mcu_esp32s3': ['ESP32-S3-WROOM-1-N16R8, decoupling, EN RC', 'RESET / BOOT buttons, USB D+/D- ESD (USBLC6-2SC6)', 'UART0 1x4 debug header (THT)'],
 '03_codec_es8388': ['ES8388 24-bit/48 kHz codec, I2S + I2C', '33R I2S series damping, 4.7k I2C pull-ups', 'AVDD ferrite filter, VREF/ADCVREF/VMID decoupling'],
 '04_analog_afe_bypass': ['TL074H on 9V_A, +4.5 V VREF buffer', 'Hi-Z input buffer, C40 = 22 pF RF cap (fix)', 'Sallen-Key anti-alias LPF, reconstruction LPF', 'True bypass: HFD4/5-LSR latching DPDT + H-bridge'],
 '05_ui_controls_leds': ['3.49in 640x172 QSPI bar touch LCD + backlight PWM', '3x EC11 encoders (ENC1-ENC3) + TCA9555 I2C expander', '3 footswitches + SW_LED_MODE (SW3)', 'SN74AHCT1G125 + 24x WS2812B-2020 RGB LED bar'],
}
for i, s in enumerate(subs):
    col, row = i % 3, i // 3
    x = 30 + col * 125; y = 60 + row * 110
    w, h = 110, 80
    su = s.uuid
    root.items.append(f'''(sheet (at {x} {y}) (size {w} {h}) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no)
  (fields_autoplaced yes)
  (stroke (width 0.254) (type solid)) (fill (color 0 0 0 0.0000)) (uuid "{su}")
  (property "Sheetname" "{s.name}" (at {x} {y - 0.7} 0) (effects (font (size 2.5 2.5) (bold yes)) (justify left bottom)))
  (property "Sheetfile" "{s.name}.kicad_sch" (at {x} {y + h + 0.7} 0) (effects (font (size 1.5 1.5)) (justify left top)))
  (instances (project "esp-pedal" (path "/{ROOT_UUID}" (page "{i+2}")))))''')
    root.text(s.title.split('\u2014', 1)[-1].strip(), x + 3, y + 8, 1.8, True)
    for j, line in enumerate(info.get(s.name, [])):
        root.text('- ' + line, x + 4, y + 16 + j * 6, 1.6)
root.text('Connectivity between sheets: every pin carries a global label; nets with the same name are one net across all sheets.', 30, 285, 2.0)

for s in sheets:
    fn = 'esp-pedal.kicad_sch' if s.name == 'root' else s.name + '.kicad_sch'
    s.write(os.path.join(OUT, fn))

custom = [ls for ls in L.values() if ls.libid.startswith('esp-pedal:')]
lib = ['(kicad_symbol_lib (version 20241209) (generator "kicad_symbol_editor") (generator_version "9.0")']
for ls in custom:
    lib.append(ls.text.replace('(symbol "esp-pedal:', '(symbol "', 1))
lib.append(')')
open(os.path.join(OUT, 'esp_pedal_custom.kicad_sym'), 'w').write('\n'.join(lib))
open(os.path.join(OUT, 'sym-lib-table'), 'w').write('''(sym_lib_table
  (version 7)
  (lib (name "esp-pedal")(type "KiCad")(uri "${KIPRJMOD}/esp_pedal_custom.kicad_sym")(options "")(descr "esp-pedal custom symbols"))
)
''')
pro_path = os.path.join(OUT, 'esp-pedal.kicad_pro')
pro = json.load(open(pro_path)) if os.path.exists(pro_path) else {"meta": {"filename": "esp-pedal.kicad_pro", "version": 3}, "libraries": {"pinned_footprint_libs": [], "pinned_symbol_libs": []}, "text_variables": {}, "boards": [], "erc": {"erc_exclusions": [], "meta": {"version": 0}, "pin_map": [], "rule_severities": {}}}
pro["sheets"] = [[ROOT_UUID, "Root"]] + [[s.uuid, s.name] for s in subs]
POWER_NETS = ["SYS", "V5_BUCK", "VBUS", "CHG_IN", "VBAT", "V9_JACK", "V9_RP", "V9_PROT", "V9_OR", "BUCK_SW", "LED_SW", "BST_SW", "BATT_NEG", "SYS_3V3A_IN"]
ns = pro.setdefault("net_settings", {"classes": [], "meta": {"version": 4}, "net_colors": None, "netclass_assignments": {}, "netclass_patterns": []})
classes = [c for c in ns.get("classes", []) if c.get("name") != "Power"]
classes.append({
    "bus_width": 12, "clearance": 0.14, "diff_pair_gap": 0.25, "diff_pair_via_gap": 0.25, "diff_pair_width": 0.2,
    "line_style": 0, "microvia_diameter": 0.3, "microvia_drill": 0.1, "name": "Power",
    "pcb_color": "rgba(0, 0, 0, 0.000)", "priority": 1, "schematic_color": "rgba(0, 0, 0, 0.000)",
    "track_width": 0.55, "via_diameter": 0.6, "via_drill": 0.3, "wire_width": 6
})
ns["classes"] = classes
ns["netclass_assignments"] = {n: ["Power"] for n in POWER_NETS}
json.dump(pro, open(pro_path, 'w'), indent=2)

parts = []
for s in subs: parts += s.parts
json.dump(parts, open(os.path.join(OUT, 'parts.json'), 'w'), indent=1)
pin_nets = {}
for s in subs:
    for (r, p), n in s.pin_nets.items(): pin_nets[f'{r}.{p}'] = n
json.dump(pin_nets, open(os.path.join(OUT, 'pin_nets.json'), 'w'), indent=0)
print('sheets', [s.name for s in sheets], 'parts', len(parts))
