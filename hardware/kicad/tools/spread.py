"""Spread + polish pass: scale placement coordinates (symbols keep size), enlarge label font,
fix footprint names. Operates on the generated sheets. Pin-accurate: every wire / no-connect is
moved with the symbol pin it belongs to."""
import sys, os, re, math
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from sexpr import kids, kid
from ksch import LibSym, xform

CFG = {  # sheet: (sx, sy)
    '01_power': (1.5, 1.25),
    '02_mcu_esp32s3': (1.6, 1.5),
    '03_codec_es8388': (1.6, 1.5),
    '04_analog_afe_bypass': (1.6, 1.4),
    '05_ui_controls_leds': (1.5, 1.35),
}
LABEL_SIZE = 1.27
FPFIX = {'Package_TO_SOT_SMD:TSSOP-8_3x3mm_P0.65mm': 'Package_SO:TSSOP-8_3x3mm_P0.65mm'}

class Q(str):
    pass

def parse(s):
    tok = re.findall(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()"]+', s)
    stack = [[]]
    for t in tok:
        if t == '(': stack.append([])
        elif t == ')':
            x = stack.pop(); stack[-1].append(x)
        else:
            if t.startswith('"'): t = Q(t[1:-1].replace('\\"', '"').replace('\\\\', '\\'))
            stack[-1].append(t)
    return stack[0][0]

def dump(x, ind=0):
    if isinstance(x, Q):
        return '"' + x.replace('\\', '\\\\').replace('"', '\\"') + '"'
    if isinstance(x, str):
        return x
    if not any(isinstance(c, list) for c in x):
        return '(' + ' '.join(dump(c) for c in x) + ')'
    out = '(' + dump(x[0])
    rest = x[1:]
    i = 0
    while i < len(rest) and not isinstance(rest[i], list):
        out += ' ' + dump(rest[i]); i += 1
    for c in rest[i:]:
        out += '\n' + '\t' * (ind + 1) + dump(c, ind + 1)
    out += '\n' + '\t' * ind + ')'
    return out

def g(v):
    return round(round(v / 1.27) * 1.27, 4)

def fmt(v):
    s = ('%.4f' % v).rstrip('0').rstrip('.')
    return s if s and s != '-0' else '0'

def lib_defs(t):
    ls = kid(t, 'lib_symbols')
    defs = {}
    for s in kids(ls, 'symbol'):
        defs[s[1]] = s
    out = {}
    for name, s in defs.items():
        txt = dump(s)
        m = kid(s, 'extends')
        if m:
            base = defs.get(m[1]) or defs.get(name.split(':')[0] + ':' + m[1])
            txt = dump(base)
        out[name] = LibSym(name, txt)
    return out

def pin_positions(t):
    defs = lib_defs(t)
    pins = {}  # (x,y) -> (delta)
    syms = []
    for s in kids(t, 'symbol'):
        libid = kid(s, 'lib_id')[1]
        at = kid(s, 'at')
        x, y, rot = float(at[1]), float(at[2]), float(at[3]) if len(at) > 3 else 0
        mir = kid(s, 'mirror'); mir = mir[1] if mir else None
        unit = int(kid(s, 'unit')[1])
        syms.append((s, x, y))
        for (num, nm, typ, px, py, ang) in defs[libid].unit_pins(unit):
            dx, dy = xform(px, py, rot, mir)
            pins[(round(x + dx, 2), round(y + dy, 2))] = (s, x, y)
    return syms, pins

def process(fn, sheet):
    sx, sy = CFG[sheet]
    t = parse(open(fn).read())
    X = lambda x: g(x * sx)
    Y = lambda y: g(y * sy)
    syms, pins = pin_positions(t)
    def delta_at(px, py):
        key = (round(px, 2), round(py, 2))
        if key in pins:
            s, x, y = pins[key]
        else:
            best = min(pins.items(), key=lambda kv: math.hypot(kv[0][0] - px, kv[0][1] - py))
            if math.hypot(best[0][0] - px, best[0][1] - py) > 0.05:
                print('  warn: no pin at', px, py, 'nearest', best[0])
            s, x, y = best[1]
        return X(x) - x, Y(y) - y
    for s, x, y in syms:
        at = kid(s, 'at')
        nx, ny = X(x), Y(y)
        at[1], at[2] = fmt(nx), fmt(ny)
        for p in kids(s, 'property'):
            pat = kid(p, 'at')
            if not pat: continue
            px, py = float(pat[1]), float(pat[2])
            if p[1] in ('Reference', 'Value'):
                pat[1] = fmt(round(nx + (px - x), 4)); pat[2] = fmt(round(ny + (py - y), 4))
            else:
                pat[1], pat[2] = fmt(nx), fmt(ny)
    labels = kids(t, 'global_label')
    lab_pts = [(round(float(kid(l, 'at')[1]), 3), round(float(kid(l, 'at')[2]), 3)) for l in labels]
    moved = [False] * len(labels)
    for w in kids(t, 'wire'):
        pts = kids(kid(w, 'pts'), 'xy')
        a = (float(pts[0][1]), float(pts[0][2])); b = (float(pts[1][1]), float(pts[1][2]))
        if (round(a[0], 2), round(a[1], 2)) in pins: pin, lab, ip, il = a, b, 0, 1
        else: pin, lab, ip, il = b, a, 1, 0
        dx, dy = delta_at(*pin)
        pts[ip][1], pts[ip][2] = fmt(round(pin[0] + dx, 3)), fmt(round(pin[1] + dy, 3))
        pts[il][1], pts[il][2] = fmt(round(lab[0] + dx, 3)), fmt(round(lab[1] + dy, 3))
        for i, l in enumerate(labels):
            if not moved[i] and abs(lab_pts[i][0] - lab[0]) < 0.01 and abs(lab_pts[i][1] - lab[1]) < 0.01:
                at = kid(l, 'at')
                at[1], at[2] = fmt(round(lab[0] + dx, 3)), fmt(round(lab[1] + dy, 3))
                moved[i] = True
                break
    if not all(moved): print('  warn: unmoved labels', moved.count(False))
    for n in kids(t, 'no_connect'):
        at = kid(n, 'at')
        x, y = float(at[1]), float(at[2])
        dx, dy = delta_at(x, y)
        at[1] = fmt(round(x + dx, 3)); at[2] = fmt(round(y + dy, 3))
    for l in labels:
        sz = kid(kid(kid(l, 'effects'), 'font'), 'size')
        sz[1] = sz[2] = fmt(LABEL_SIZE)
    for tx in kids(t, 'text'):
        at = kid(tx, 'at')
        at[1] = fmt(X(float(at[1]))); at[2] = fmt(Y(float(at[2])))
    out = dump(t)
    for a, b in FPFIX.items(): out = out.replace(a, b)
    open(fn, 'w').write(out + '\n')

if __name__ == '__main__':
    root = sys.argv[1]
    for sheet in CFG:
        print(sheet)
        process(os.path.join(root, sheet + '.kicad_sch'), sheet)
    print('spread done')
