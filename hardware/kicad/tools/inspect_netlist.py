import json, os, sys
sys.path.insert(0, os.path.dirname(__file__))
import sexpr
import pcbnew

root = "/workspace/esp-pedal/hardware/kicad"
with open(os.path.join(root, "esp-pedal.net")) as f:
    net_tree = sexpr.parse(f.read())

comps = {}
nets = {}
for item in net_tree:
    if isinstance(item, list) and len(item) > 0:
        if item[0] == "components":
            for c in item[1:]:
                if isinstance(c, list) and c[0] == "comp":
                    ref = val = fp = ""
                    for f in c[1:]:
                        if isinstance(f, list):
                            if f[0] == "ref": ref = f[1]
                            elif f[0] == "value": val = f[1]
                            elif f[0] == "footprint": fp = f[1]
                    comps[ref] = {"ref": ref, "value": val, "footprint": fp}
        elif item[0] == "nets":
            for n in item[1:]:
                if isinstance(n, list) and n[0] == "net":
                    code = name = ""
                    nodes = []
                    for f in n[1:]:
                        if isinstance(f, list):
                            if f[0] == "code": code = int(f[1])
                            elif f[0] == "name": name = f[1]
                            elif f[0] == "node":
                                nref = npin = ""
                                for nf in f[1:]:
                                    if isinstance(nf, list):
                                        if nf[0] == "ref": nref = nf[1]
                                        elif nf[0] == "pin": npin = nf[1]
                                nodes.append((nref, npin))
                    nets[name] = {"code": code, "nodes": nodes}

print(f"Netlist components: {len(comps)}, nets: {len(nets)}")

fp_root = "/usr/share/kicad/footprints"
pad_mismatches = []
fp_sizes = {}
fp_cache = {}
for ref, c in sorted(comps.items()):
    fp_key = c["footprint"]
    if fp_key not in fp_cache:
        lib, name = fp_key.split(":", 1)
        lib_path = os.path.join(fp_root, f"{lib}.pretty")
        fp = pcbnew.FootprintLoad(lib_path, name)
        if fp is None:
            pad_mismatches.append((ref, "LOAD_FAILED", fp_key))
            fp_cache[fp_key] = set()
            continue
        fp_cache[fp_key] = set(p.GetNumber() for p in fp.Pads())
        bb = fp.GetBoundingBox(False, False)
        fp_sizes[fp_key] = (round(bb.GetWidth()/1e6, 2), round(bb.GetHeight()/1e6, 2), len(fp.Pads()))

for name, ndata in nets.items():
    for ref, pin in ndata["nodes"]:
        c = comps.get(ref)
        if not c:
            pad_mismatches.append((ref, pin, "MISSING_COMP"))
            continue
        fp_key = c["footprint"]
        if pin not in fp_cache.get(fp_key, set()):
            pad_mismatches.append((ref, pin, f"NOT_IN_{fp_key}({sorted(fp_cache.get(fp_key, set()))})"))

print(f"Pad mismatches: {len(pad_mismatches)}")
for m in pad_mismatches[:20]:
    print("  MISMATCH:", m)

print("\nTop 20 nets by node count:")
for name, ndata in sorted(nets.items(), key=lambda kv: -len(kv[1]["nodes"]))[:20]:
    print(f"  {len(ndata['nodes']):3d} pads : {name}")

multi_nets = {k: v for k, v in nets.items() if len(v["nodes"]) >= 2}
total_conns = sum(len(v["nodes"]) - 1 for v in multi_nets.values())
non_gnd_conns = sum(len(v["nodes"]) - 1 for k, v in multi_nets.items() if k != "GND")
print(f"\nMulti-pad nets: {len(multi_nets)}, total MST edges: {total_conns}, non-GND edges: {non_gnd_conns}")

print("\nFootprint sizes (W x H mm, pads):")
for k, v in sorted(fp_sizes.items()):
    print(f"  {v[0]:6.2f} x {v[1]:6.2f} mm ({v[2]:2d} pads)  {k}")

with open(os.path.join(root, "parts.json")) as f:
    parts = json.load(f)
by_sheet = {}
for p in parts:
    by_sheet.setdefault(p["sheet"], []).append(p["ref"])
print("\nParts by sheet:")
for s, refs in sorted(by_sheet.items()):
    print(f"  {s}: {len(refs)} parts")
