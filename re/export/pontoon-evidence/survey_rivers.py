#!/usr/bin/env python3
"""#333 corpus survey: every scenario .MHX river hex (u2 & 0x40). Counts pre-placed pontoons (0x2000),
the overlay classes sharing river hexes, whether TRANSFX has u2|0x2000 (00414700 at 410570), and whether a
pontoon tile passes 00410980 (BasePat, then 004990e0 on the Stream column against u13 with the river lead digit).
Usage: survey_rivers.py <CWG2DATA dir>"""
import sys, os, glob, collections
D = sys.argv[1]
def rows(p):
    with open(p, encoding='latin-1') as f:
        lines = [l.rstrip('\r\n').split('\t') for l in f]
    return lines[0], lines[1:]
h, tr = rows(os.path.join(D, 'SPREAD/TILEINFO.TXT'))
col = {n.strip(): i for i, n in enumerate(h)}
tiles = []
mask = {}
for r in tr:
    try: tid = int(r[0])
    except: continue
    if not 0 < tid < 10000: continue
    try: m = int(r[1])
    except: continue
    mask[tid] = m
    def lst(c, d):
        v = [x.strip().strip('"') for x in r[col[c]].strip('"').split(',') if x.strip().strip('"') != ''] if col[c] < len(r) else []
        out = [int(x) for x in v][:4]
        return out + [d] * (4 - len(out))
    tiles.append(dict(id=tid, mask=m, base=lst('BasePat', 99), stream=lst('Stream', 5555555)))
h2, tx = rows(os.path.join(D, 'SPREAD/TRANSFX.TXT'))
trans = set()
for r in tx:
    try: trans.add(int(r[0]))
    except: pass
def digits(v):
    s = '%07d' % v
    return [int(c) for c in s[-7:]]
def m4990e0(pats, code, u2):
    a = digits(code)
    for p in pats:
        b = digits(p)
        if all(b[i] == a[i] or b[i] == 9 or a[i] == 9 for i in range(1, 7)):
            leads = []
            if u2 & 0x20: leads.append(1)
            if u2 & 0x40: leads.append(2)
            if u2 & 0x60: leads.append(3)
            if (u2 & 0x20) or not (u2 & 0x40): leads.append(4)
            for lead in leads:
                a2 = [lead] + a[1:]
                for q in pats:
                    c = digits(q)
                    if all(c[i] == a2[i] or c[i] == 9 or a2[i] == 9 for i in range(7)): return True
            if (u2 & 0x60): return False
            a2 = [0] + a[1:]
            return any(all(digits(q)[i] == a2[i] or digits(q)[i] == 9 or a2[i] == 9 for i in range(7)) for q in pats)
    return False
stats = collections.Counter(); overl = collections.Counter(); files = collections.Counter()
for p in sorted(glob.glob(os.path.join(D, 'SCENARIO/*.MHX'))):
    for line in open(p, encoding='latin-1'):
        f = line.rstrip('\r\n').split('\t')
        if len(f) < 18: continue
        u2 = int(f[2]); l3 = [int(x) for x in f[3].split(',') if x.strip()]
        if not u2 & 0x40: continue
        stats['river'] += 1; files[os.path.basename(p)] += 1
        for t in l3:
            if t != 99999: overl[hex(mask.get(t, 0))] += 1
        if u2 & 0x2000: stats['pontoon already'] += 1; continue
        if (u2 | 0x2000) not in trans: stats['no TRANSFX row'] += 1; continue
        u5 = int(f[5]); u13 = int(f[13])
        ok = any(t['mask'] & 0x2000 and (t['base'][0] == 0 or (u5 & 255) in t['base']) and m4990e0(t['stream'], u13, u2)
                 for t in tiles)
        stats['buildable' if ok else 'no pontoon tile'] += 1
print('river hexes:', dict(stats))
print('scenarios with rivers:', len(files), 'of', len(glob.glob(os.path.join(D, 'SCENARIO/*.MHX'))))
print('overlay masks on river hexes:', dict(overl.most_common()))
