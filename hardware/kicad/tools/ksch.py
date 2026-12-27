"""Minimal KiCad 9 schematic writer for esp-pedal (label-per-pin connectivity)."""
import math, uuid, re, glob, os
SYMDIR = '/usr/share/kicad/symbols/'
NS = uuid.UUID('6f1c2a4e-3b7d-4e8a-9c5f-2b1d0e9a7c31')
def U(*k): return str(uuid.uuid5(NS, '|'.join(map(str, k))))

def raw_symbol(lib, name):
    t = open(SYMDIR + lib).read()
    key = '\n\t(symbol "%s"' % name
    i = t.index(key) + 2
    d = 0; ins = False; skip = False
    for j in range(i, len(t)):
        c = t[j]
        if ins:
            if skip: skip = False; continue
            if c == '\\': skip = True; continue
            if c == '"': ins = False
            continue
        if c == '"': ins = True
        elif c == '(': d += 1
        elif c == ')':
            d -= 1
            if d == 0: return t[i:j+1]
    raise Exception('unbalanced')

def _blocks(s, key):
    """top-level sub-blocks (key ...) inside s"""
    out = []; d = 0; ins = False; skip = False; start = None
    for j, c in enumerate(s):
        if ins:
            if skip: skip = False; continue
            if c == '\\': skip = True; continue
            if c == '"': ins = False
            continue
        if c == '"': ins = True; continue
        if c == '(':
            if d == 1 and s.startswith('(' + key, j): start = j
            d += 1
        elif c == ')':
            d -= 1
            if d == 1 and start is not None:
                out.append(s[start:j+1]); start = None
    return out

class LibSym:
    def __init__(s, libid, text):
        s.libid = libid; s.text = text
        s.pins = {}   # unit -> list of (num, name, type, x, y, angle)
        s.units = set()
        for sub in _blocks(text, 'symbol "'):
            m = re.match(r'\(symbol ".*_(\d+)_(\d+)"', sub)
            unit = int(m.group(1))
            s.units.add(unit)
            for p in _blocks(sub, 'pin '):
                at = re.search(r'\(at ([-\d.]+) ([-\d.]+) (\d+)\)', p)
                num = re.search(r'\(number "([^"]*)"', p).group(1)
                nm = re.search(r'\(name "([^"]*)"', p).group(1)
                typ = p.split()[1]
                s.pins.setdefault(unit, []).append((num, nm, typ, float(at.group(1)), float(at.group(2)), int(at.group(3))))
    def unit_pins(s, unit):
        res = list(s.pins.get(0, []))
        if unit != 0: res += s.pins.get(unit, [])
        return res

def load_lib(lib, name, libnick=None, _flat=False):
    libnick = libnick or lib.replace('.kicad_sym', '')
    t = raw_symbol(lib, name)
    m = re.search(r'\(extends "([^"]+)"\)', t)
    if False:  # derived symbols are flattened (keeps sheet loading robust)
        # keep derived symbols exactly as the library stores them (parent + derived with extends),
        # which avoids ERC lib_symbol_mismatch; pins are parsed from the flattened copy
        b = m.group(1)
        flat = load_lib(lib, name, libnick, _flat=True)
        base = raw_symbol(lib, b).replace('(symbol "%s"' % b, '(symbol "%s:%s"' % (libnick, b), 1)
        t2 = t.replace('(symbol "%s"' % name, '(symbol "%s:%s"' % (libnick, name), 1)
        ls = LibSym.__new__(LibSym)
        ls.libid = flat.libid; ls.pins = flat.pins; ls.units = flat.units
        ls.text = base + '\n' + t2
        return ls
    if m:
        base = raw_symbol(lib, m.group(1))
        b = m.group(1)
        base = base.replace('(symbol "%s"' % b, '(symbol "%s"' % name, 1).replace('(symbol "%s_' % b, '(symbol "%s_' % name)
        # override properties from derived
        for prop in _blocks(t, 'property "'):
            pn = re.match(r'\(property "([^"]+)"', prop).group(1)
            for bp in _blocks(base, 'property "'):
                if re.match(r'\(property "([^"]+)"', bp).group(1) == pn:
                    base = base.replace(bp, prop, 1); break
        t = base
    t = t.replace('(symbol "%s"' % name, '(symbol "%s:%s"' % (libnick, name), 1)
    return LibSym('%s:%s' % (libnick, name), t)

def custom_symbol(libnick, name, pins, w, h, ref='U', value=None, pin_names=True):
    """pins: list of (num, name, type, side) side in L R T B; auto stacked."""
    value = value or name
    sides = {'L': [], 'R': [], 'T': [], 'B': []}
    for p in pins: sides[p[3]].append(p)
    body = []
    nL, nR = len(sides['L']), len(sides['R'])
    rows = max(nL, nR, 1)
    H = max(h, rows * 2.54 + 2.54)
    W = w
    body.append(f'(rectangle (start {-W/2} {H/2}) (end {W/2} {-H/2}) (stroke (width 0.254) (type default)) (fill (type background)))')
    plist = []
    def emit(num, nm, typ, x, y, ang):
        plist.append(f'(pin {typ} line (at {x} {y} {ang}) (length 2.54) (name "{nm}" (effects (font (size 1.27 1.27)))) (number "{num}" (effects (font (size 1.27 1.27)))))')
    for i, (num, nm, typ, _) in enumerate(sides['L']):
        y = (len(sides['L']) - 1) * 1.27 - i * 2.54
        emit(num, nm, typ, -W/2 - 2.54, y, 0)
    for i, (num, nm, typ, _) in enumerate(sides['R']):
        y = (len(sides['R']) - 1) * 1.27 - i * 2.54
        emit(num, nm, typ, W/2 + 2.54, y, 180)
    for i, (num, nm, typ, _) in enumerate(sides['T']):
        x = -(len(sides['T']) - 1) * 1.27 + i * 2.54
        emit(num, nm, typ, x, H/2 + 2.54, 270)
    for i, (num, nm, typ, _) in enumerate(sides['B']):
        x = -(len(sides['B']) - 1) * 1.27 + i * 2.54
        emit(num, nm, typ, x, -H/2 - 2.54, 90)
    hide = '' if pin_names else '(pin_names (offset 0.508) (hide yes))'
    t = f'''(symbol "{libnick}:{name}" {hide} (exclude_from_sim no) (in_bom yes) (on_board yes)
  (property "Reference" "{ref}" (at 0 {H/2+5.08} 0) (effects (font (size 1.27 1.27))))
  (property "Value" "{value}" (at 0 {-H/2-5.08} 0) (effects (font (size 1.27 1.27))))
  (property "Footprint" "" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))
  (property "Datasheet" "" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))
  (property "Description" "" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))
  (symbol "{name}_0_1" {' '.join(body)})
  (symbol "{name}_1_1" {' '.join(plist)})
  (embedded_fonts no))'''
    return LibSym(f'{libnick}:{name}', t)

def xform(px, py, rot, mirror):
    x, y = px, -py
    if mirror == 'x': y = -y
    if mirror == 'y': x = -x
    a = math.radians(rot)
    return (x*math.cos(a) + y*math.sin(a), -x*math.sin(a) + y*math.cos(a))

def q(s): return '"' + str(s).replace('\\', '\\\\').replace('"', '\\"') + '"'

class Sheet:
    def __init__(s, name, paper='A2', title='', root_uuid=None, sheet_uuid=None, page='1'):
        s.name = name; s.paper = paper; s.title = title
        s.uuid = sheet_uuid or U('sheet', name)
        s.root_uuid = root_uuid
        s.page = page
        s.libsyms = {}
        s.items = []
        s.parts = []   # metadata for BOM / linter
        s.pin_nets = {}  # (ref,pin) -> net
    def add_lib(s, ls): s.libsyms[ls.libid] = ls
    def path(s):
        return '/' + s.root_uuid if s.root_uuid is None else f'/{s.root_uuid}/{s.uuid}'
    def place(s, ls, ref, value, x, y, nets, rot=0, mirror=None, unit=1, footprint='', lcsc='', fields=None,
              stub=2.54, ref_at=None, val_at=None, in_bom=True, on_board=True, dnp=False, hide_value=False,
              populate='Yes', comment=None, kind=None):
        s.add_lib(ls)
        x = round(round(x/1.27)*1.27, 4); y = round(round(y/1.27)*1.27, 4)
        ox0, oy0 = x, y
        m = f'(mirror {mirror})' if mirror else ''
        inst_path = s.path()
        props = []
        ra = ref_at or (x, y - 7.62, 0)
        va = val_at or (x, y + 7.62, 0)
        if ref_at: ra = (x + (ref_at[0]-ox0), y + (ref_at[1]-oy0), ref_at[2])
        if val_at: va = (x + (val_at[0]-ox0), y + (val_at[1]-oy0), val_at[2])
        props.append(f'(property "Reference" {q(ref)} (at {ra[0]} {ra[1]} {ra[2]}) (effects (font (size 1.27 1.27)){" (hide yes)" if ref.startswith("#") else ""}))')
        props.append(f'(property "Value" {q(value)} (at {va[0]} {va[1]} {va[2]}) (effects (font (size 1.27 1.27)){" (hide yes)" if hide_value else ""}))')
        props.append(f'(property "Footprint" {q(footprint)} (at {x} {y} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        props.append(f'(property "Datasheet" "" (at {x} {y} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        props.append(f'(property "Description" "" (at {x} {y} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        if lcsc:
            props.append(f'(property "LCSC" {q(lcsc)} (at {x} {y} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        for k, v in (fields or {}).items():
            props.append(f'(property {q(k)} {q(v)} (at {x} {y} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        pinblk = ''.join(f' (pin "{p[0]}" (uuid "{U(s.name, ref, unit, p[0])}"))' for p in ls.unit_pins(unit))
        s.items.append(f'(symbol (lib_id "{ls.libid}") (at {x} {y} {rot}) {m} (unit {unit}) (exclude_from_sim no) (in_bom {"yes" if in_bom else "no"}) (on_board {"yes" if on_board else "no"}) (dnp {"yes" if dnp else "no"}) (uuid "{U(s.name, ref, unit)}")\n' + '\n'.join(props) + pinblk + f'\n(instances (project "esp-pedal" (path "{inst_path}" (reference "{ref}") (unit {unit})))))')
        for (num, nm, typ, px, py, ang) in ls.unit_pins(unit):
            dx, dy = xform(px, py, rot, mirror)
            ax, ay = round(x + dx, 3), round(y + dy, 3)
            # outward direction: pin angle points from connection end to body; outward is opposite
            od = {0: (1, 0), 180: (-1, 0), 90: (0, -1), 270: (0, 1)}[ang]  # lib direction into body
            ox, oy = xform(px + od[0], py + od[1], rot, mirror)
            vx, vy = (x + ox) - ax, (y + oy) - ay
            L = math.hypot(vx, vy); vx, vy = vx / L, vy / L
            net = nets.get(num, None)
            if net is None:
                if typ == 'no_connect': continue
                s.items.append(f'(no_connect (at {ax} {ay}) (uuid "{U(s.name, ref, unit, num, "nc")}") )')
                s.pin_nets[(ref, num)] = None
                continue
            if net == 'NC':
                s.items.append(f'(no_connect (at {ax} {ay}) (uuid "{U(s.name, ref, unit, num, "nc")}"))')
                s.pin_nets[(ref, num)] = None
                continue
            ex, ey = round(ax + vx * stub, 3), round(ay + vy * stub, 3)
            s.items.append(f'(wire (pts (xy {ax} {ay}) (xy {ex} {ey})) (stroke (width 0) (type default)) (uuid "{U(s.name, ref, unit, num, "w")}"))')
            if abs(vx) > 0.5:
                ang_l = 180 if vx < 0 else 0
                just = 'right' if vx < 0 else 'left'
            else:
                ang_l = 90 if vy < 0 else 270
                just = 'left'
            s.items.append(f'(global_label {q(net)} (shape passive) (at {ex} {ey} {ang_l}) (effects (font (size 1.0 1.0)) (justify {just})) (uuid "{U(s.name, ref, unit, num, "l")}"))')
            s.pin_nets[(ref, num)] = net
        if not ref.startswith('#') and unit == 1 or (not ref.startswith('#') and ref not in [p['ref'] for p in s.parts]):
            if ref not in [p['ref'] for p in s.parts]:
                s.parts.append(dict(ref=ref, value=value, footprint=footprint, lcsc=lcsc, populate=populate, comment=comment or value, sheet=s.name, kind=kind))
        return s
    def text(s, txt, x, y, size=2.0, bold=False):
        s.items.append(f'(text {q(txt)} (exclude_from_sim no) (at {x} {y} 0) (effects (font (size {size} {size}){" (bold yes)" if bold else ""}) (justify left bottom)) (uuid "{U(s.name, "t", txt, x, y)}"))')
    def rect(s, x1, y1, x2, y2):
        s.items.append(f'(rectangle (start {x1} {y1}) (end {x2} {y2}) (stroke (width 0.2) (type dash)) (fill (type none)) (uuid "{U(s.name, "r", x1, y1, x2, y2)}"))')
    def sheet_block(s, name, fname, x, y, w, h, page):
        s.items.append(f'''(sheet (at {x} {y}) (size {w} {h}) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no)
  (stroke (width 0.254) (type solid)) (fill (color 0 0 0 0.0000)) (uuid "{U('rootsheet', name)}")
  (property "Sheetname" {q(name)} (at {x} {y - 0.7} 0) (effects (font (size 2 2) (bold yes)) (justify left bottom)))
  (property "Sheetfile" {q(fname)} (at {x} {y + h + 0.7} 0) (effects (font (size 1.27 1.27)) (justify left top))))''')
    def write(s, fn, extra_title=None):
        tb = f'''(title_block (title {q(s.title)}) (date "2026-12-27") (rev "2.2") (company "2BitOrNot2Bit") (comment 1 "esp-pedal - Open-Source ESP32-S3 Guitar Effects Pedal") (comment 2 "Open-source hardware, CERN-OHL-S / MIT"))'''
        out = [f'(kicad_sch (version 20250114) (generator "eeschema") (generator_version "9.0") (uuid "{s.uuid}") (paper "{s.paper}")', tb, '(lib_symbols']
        for ls in s.libsyms.values(): out.append(ls.text)
        out.append(')')
        out += s.items
        out.append(f'(sheet_instances (path "/" (page "{s.page}")))' if s.root_uuid is None else '')
        out.append('(embedded_fonts no))')
        open(fn, 'w').write('\n'.join(out))
