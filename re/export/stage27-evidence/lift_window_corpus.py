# Stage 27 (#51): how often the 0048dee0 lift window is visible on shipped data.
# After 004974c0 (48e454) the attacker's +0x8c is -1, so each defender's 00463f20 (48e47b) reads the
# attacker's hex as cell -1 (all zero: elevation 0, .TMD row 0 overlaid; combat.md Stage 16 T1 Q15).
# The port's kShortNoReturn path reads the attacker's real hex. This counts Specialists (UNITTYPE 1003,
# class 3, the only Range-1 carriers) whose hex elevation (.MHX field 6) is non-zero, the stacked ones
# (the 00412950 roster-order rebuild), and the WEAPON.TXT Range-1 rows by UnitType.
# usage: lift_window_corpus.py DATA_DIR      (python3 -I)
import sys, glob, os, collections
data = sys.argv[1]
def rows(path, minf):
    for line in open(path, encoding='latin-1'):
        f = line.rstrip('\r\n').split('\t')
        if len(f) >= minf and f[0].strip().isdigit(): yield f
# WEAPON.TXT: Range is column 17, UnitType column 2; ';' rows are disabled
rng = collections.Counter()
for line in open(os.path.join(data, 'SPREAD/WEAPON.TXT'), encoding='latin-1'):
    f = line.rstrip('\r\n').split('\t')
    if len(f) > 18 and f[17].strip().lstrip('-').isdigit() and (f[0].strip().isdigit() or f[0].strip() == ';'):
        if int(f[17]) == 1: rng[('enabled' if f[0].strip().isdigit() else 'disabled', f[2].strip())] += 1
print('WEAPON.TXT Range==1 rows by (state, UnitType):', sorted(rng.items()))
stack = {}
for f in rows(os.path.join(data, 'SPREAD/UNITTYPE.TXT'), 5): stack[int(f[0])] = (int(f[2]), int(f[4]))
print('UNITTYPE id -> (class, Stack):', sorted(stack.items()))
form = collections.Counter(); tot = collections.Counter(); tmd0 = collections.Counter(); ex = []
for mp in sorted(glob.glob(os.path.join(data, 'SCENARIO/*.MHX'))):
    name = os.path.basename(mp)[:-4]
    elev = {int(f[0]): int(f[6]) for f in rows(mp, 19)}
    units = [dict(idx=i, id=int(f[0]), typ=int(f[4]), hex=int(f[12]), arr=int(f[13]), side=int(f[19]))
             for i, f in enumerate(rows(os.path.join(data, 'SCENARIO', name + '.UDT'), 20))]
    for f in rows(os.path.join(data, 'SCENARIO', name + '.UDT'), 20):   # .UDT col 18 = formation (+0xb0)
        if int(f[4]) == 1003: form[(f[18].strip(), 'reinforcement' if int(f[13]) else 'on map')] += 1
    t = open(os.path.join(data, 'SCENARIO', name + '.TMD'), encoding='latin-1').readline().split()
    tmd0[t[0] if t else 'empty'] += 1
    byhex = collections.defaultdict(list)
    for u in units:
        if u['arr'] == 0: byhex[u['hex']].append(u)
    for u in units:
        if u['typ'] != 1003: continue
        tot['specialists'] += 1
        if u['arr'] != 0: tot['reinforcement'] += 1; 
        e = elev.get(u['hex'])
        if e is None: tot['hex not on map'] += 1; continue
        tot['own hex elevation != 0' if e != 0 else 'own hex elevation == 0'] += 1
        if u['arr'] == 0 and len(byhex[u['hex']]) == 2:
            mate = [m for m in byhex[u['hex']] if m is not u][0]
            tot['stacked at start'] += 1
            tot['stacked at start, mate Stack tier %d' % stack[mate['typ']][1]] += 1
            if len(ex) < 5: ex.append((name, u['id'], u['hex'], 'mate', mate['id'], mate['typ']))
for k, v in sorted(tot.items()): print('%-40s %d' % (k, v))
print('.TMD row 0 col 0 over the maps:', sorted(tmd0.items()))
print('stacked examples:', ex)
print('Specialist .UDT col 18 (formation) by (value, state):', sorted(form.items()))
