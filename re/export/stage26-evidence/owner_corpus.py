# Stage 26 (#77): .MHX field 7 (cell +0x3c owner, loader 413fa1) over the shipped corpus, cross-tabulated with
# the load-time occupant (UDT field 12 hexId, field 13 arrivalTurn == 0, field 19 side), list8 (field 8, VP
# value per side) and list18 (field 18, cell +0x98[side]). Then the two shipped saves (written by the original
# from live memory) against their base scenario TUTORIAL.
# usage: owner_corpus.py DATA_DIR
import sys, glob, os, collections
data = sys.argv[1]
def mhx(path):
    out = {}
    for line in open(path, encoding='latin-1'):
        f = line.rstrip('\r\n').split('\t')
        if len(f) < 19 or not f[0].strip().isdigit(): continue
        out[int(f[0])] = dict(owner=int(f[7]), l8=tuple(int(x) for x in f[8].split(',')[:2]),
                              l18=tuple(int(x) for x in f[18].split(',')[:2]), l10=f[10])
    return out
def udt(path):
    out = []
    for line in open(path, encoding='latin-1'):
        f = line.rstrip('\r\n').split('\t')
        if len(f) < 20 or not f[0].strip().isdigit(): continue
        out.append(dict(id=int(f[0]), hex=int(f[12]), arr=int(f[13]), side=int(f[19]), name=f[2]))
    return out
def occ(units):   # 00412950's occupant loop: roster order, +0x98 == 0; the LAST occupant's side wins (412b1d)
    o = {}; mixed = 0
    for u in units:
        if u['arr'] == 0:
            if u['hex'] in o and o[u['hex']] != u['side']: mixed += 1
            o[u['hex']] = u['side']
    return o, mixed
dist = collections.Counter(); xt = collections.Counter(); permap_flip = collections.Counter(); mixed_total = 0
vp_flip = collections.Counter(); ex = []; nunits = 0; offmap = 0
for mp in sorted(glob.glob(os.path.join(data, 'SCENARIO/*.MHX'))):
    name = os.path.basename(mp)[:-4]
    m = mhx(mp); units = udt(os.path.join(data, 'SCENARIO', name + '.UDT'))
    o, mixed = occ(units); mixed_total += mixed; nunits += sum(1 for u in units if u['arr'] == 0)
    offmap += sum(1 for h in o if h not in m)
    for h, c in m.items():
        dist[c['owner']] += 1
        kind = ('VP' if sum(c['l8']) > 0 else 'noVP') + ('+supply' if sum(c['l18']) > 0 else '')
        who = 'occ side %d' % o[h] if h in o else 'empty'
        xt[(kind, 'file owner %d' % c['owner'], who)] += 1
        if h in o and o[h] != c['owner']:
            permap_flip[name] += 1
            vp_flip[(kind, c['owner'], o[h])] += 1
            if sum(c['l8']) > 0 or sum(c['l18']) > 0: ex.append((name, h, 'file owner', c['owner'], 'occupant side', o[h], 'list8', c['l8'], 'list18', c['l18']))
print('SCENARIO: field 7 distribution over all hexes:', sorted(dist.items()))
print('on-map units (arrivalTurn 0):', nunits, ' occupied hexes off the MHX:', offmap, ' mixed-side stacks:', mixed_total)
print('crosstab (hex kind, file owner, load-time occupant):')
for k, v in sorted(xt.items()): print('  ', k, v)
print('occupied hexes whose file owner != occupant side (the load pass 412b90 rewrites these):', sum(permap_flip.values()),
      'in', len(permap_flip), 'maps')
print('  by (kind, file owner, occupant side):', sorted(vp_flip.items(), key=str))
print('  VP or supply hexes among them:', len(ex))
for e in ex[:200]: print('    ', e)
# --- saves
print('==== SAVEGAME vs TUTORIAL')
base_m = mhx(os.path.join(data, 'SCENARIO/TUTORIAL.MHX')); base_u = {u['id']: u for u in udt(os.path.join(data, 'SCENARIO/TUTORIAL.UDT'))}
bo, _ = occ(base_u.values())
for s in ('TUTOR1', 'TUTOR2'):
    sm = mhx(os.path.join(data, 'SAVEGAME', s + '.MHX')); su = udt(os.path.join(data, 'SAVEGAME', s + '.UDT'))
    so, mixed = occ(su)
    print(s, 'hexes', len(sm), 'same hex set as TUTORIAL:', set(sm) == set(base_m), 'on-map units', sum(1 for u in su if u['arr'] == 0), 'mixed', mixed)
    print('  saved field 7 distribution:', sorted(collections.Counter(c['owner'] for c in sm.values()).items()),
          ' base:', sorted(collections.Counter(c['owner'] for c in base_m.values()).items()))
    c = collections.Counter(); rows = []
    for h in sm:
        ch = sm[h]['owner'] != base_m[h]['owner']
        inocc = h in so
        c[('owner changed vs scenario' if ch else 'owner same', 'occupied in save' if inocc else 'empty in save')] += 1
        if inocc: c[('occupied in save', 'owner == occupant side' if sm[h]['owner'] == so[h] else 'owner != occupant side')] += 1
        if ch or (inocc and sm[h]['owner'] != so[h]):
            rows.append((h, 'base owner', base_m[h]['owner'], 'saved owner', sm[h]['owner'], 'save occ side', so.get(h), 'base occ side', bo.get(h), 'list8', sm[h]['l8']))
    for k, v in sorted(c.items()): print('  ', k, v)
    # units that never moved (same hex as scenario) on a hex whose scenario owner differed from their side
    still = [(u['id'], u['hex'], u['side'], base_m[u['hex']]['owner'], sm[u['hex']]['owner']) for u in su
             if u['arr'] == 0 and u['id'] in base_u and base_u[u['id']]['hex'] == u['hex'] and base_u[u['id']]['arr'] == 0
             and base_m[u['hex']]['owner'] != u['side']]
    print('  units still on their scenario hex where scenario field 7 != unit side: (id, hex, side, base owner, saved owner)', len(still))
    for r in still: print('     ', r)
    print('  changed/mismatching hexes:', len(rows))
    for r in rows[:80]: print('     ', r)
