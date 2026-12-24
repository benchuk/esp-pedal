#!/usr/bin/env python3
"""Export jlcpcb_bom.csv from parts.json (JLCPCB BOM columns)."""
import json, csv, os, re, collections
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
parts = json.load(open(os.path.join(HERE, 'parts.json')))
TBD_VALUES = set()
def natkey(r):
    m = re.match(r'([A-Za-z#]+)(\d+)', r); return (m.group(1), int(m.group(2))) if m else (r, 0)
groups = collections.OrderedDict()
for p in parts:
    if p['value'] == 'PWR_FLAG' or p['ref'].startswith('#FLG'): continue
    pop = 'DNP' if (p['populate'].startswith('DNP') or p['populate'] == 'Mechanical') else 'Yes'
    lcsc = p['lcsc'] or ''
    if p['value'] in TBD_VALUES: lcsc = 'TBD'
    key = (p['comment'], p['footprint'], lcsc, pop)
    groups.setdefault(key, []).append(p['ref'])
rows = []
for (c, f, l, pop), refs in groups.items():
    refs = sorted(refs, key=natkey)
    rows.append([c, ','.join(refs), f, l, len(refs), pop])
rows.sort(key=lambda r: (r[5] != 'Yes', natkey(r[1].split(',')[0])))
with open(os.path.join(HERE, 'jlcpcb_bom.csv'), 'w', newline='') as fh:
    w = csv.writer(fh); w.writerow(['Comment','Designator','Footprint','LCSC Part #','Qty','Populate']); w.writerows(rows)
tot = sum(r[4] for r in rows)
print('BOM lines', len(rows), 'total parts', tot)
print('populated lines', sum(r[5]=='Yes' for r in rows), 'populated parts', sum(r[4] for r in rows if r[5]=='Yes'))
print('DNP lines', sum(r[5]=='DNP' for r in rows), 'DNP parts', sum(r[4] for r in rows if r[5]=='DNP'))
print('lines with LCSC', sum(1 for r in rows if r[3] and r[3]!='TBD'), 'TBD lines', sum(1 for r in rows if r[3]=='TBD'), 'TBD parts', sum(r[4] for r in rows if r[3]=='TBD'))
print('populated SMD-assembled parts (excl THT)', sum(r[4] for r in rows if r[5]=='Yes' and 'THT' not in ''))
