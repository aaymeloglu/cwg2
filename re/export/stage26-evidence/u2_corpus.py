# Stage 26 (#85): 00412950's u2 recompute vs the loaded .MHX field 2, for EVERY hex of EVERY shipped map.
# Extends re/export/stage21-evidence/abatis_corpus.py (abatis hexes only). Faithful details pinned from bytes:
#  - TILEINFO loader 004131e0: a line is a row when 0 < atoi(line) < 10000; fields are strtok(line, "\t")
#    tokens (delimiter bytes at 004eb8f8 = "\t"), so EMPTY fields collapse and later tokens shift left;
#    token 1 -> row+0x18 (TerrFx), token 8 -> row+0x1c (Overlay); defaults 0.
#  - 00412950 loop 4129cc..412a69 over rows in file order; base match sets u2 = TerrFx (0x8000 -> 004740f0(u2,0x8000));
#    after a base match, list3[0]==99999 ends the scan (412a0b); a row with Overlay != 0 matching the FIRST of the
#    four list3 slots that equals its id does u2 = 004740f0(u2, TerrFx).
#  - 004740d0(a,b) = (a/b)&1 (C division; 0 when b==0); 004740f0(a,b) = a if 004740d0(a,b) else a+b, with the
#    special case b==0x80 and 004740d0(a,4) -> a.
# usage: u2_corpus.py DATA_DIR   (DATA_DIR = iso/CWG2DATA)
import sys, glob, os, collections, re
data = sys.argv[1]
def atoi(s):
    m = re.match(r'\s*([+-]?\d+)', s); return int(m.group(1)) if m else 0
def cdiv(a, b):
    q = abs(a) // abs(b); return q if (a < 0) == (b < 0) else -q
def test(a, b):          # 004740d0
    if b == 0: return 0
    q = cdiv(a, b); return (abs(q) & 1) * (1 if q >= 0 else -1)
def addflag(a, b):       # 004740f0
    if b == 0x80 and test(a, 4): return a
    return a if test(a, b) else a + b
rows = []; rows_split = {}
for line in open(os.path.join(data, 'SPREAD/TILEINFO.TXT'), encoding='latin-1'):
    if not (0 < atoi(line) < 10000): continue
    tok = [t for t in line.split('\t') if t != '']            # strtok semantics
    rid = atoi(tok[0]); fx = atoi(tok[1]) if len(tok) > 1 else 0; ov = atoi(tok[8]) if len(tok) > 8 else 0
    rows.append((rid, fx, ov))
    f = line.rstrip('\r\n').split('\t')                       # Stage 21's positional parse, for comparison
    rows_split[rid] = (atoi(f[1]) if len(f) > 1 else 0, atoi(f[8]) if len(f) > 8 else 0)
byId = {}
for r in rows: byId.setdefault(r[0], r)
shift = {r[0]: (r[1:], rows_split[r[0]]) for r in rows if r[1:] != rows_split[r[0]]}
print('TILEINFO rows', len(rows), 'distinct ids', len(byId))
print('rows where strtok parse != positional parse (id: strtok(fx,ov) vs positional):', len(shift))
print('  ', sorted(shift.items())[:80])
def recompute(tileId, list3, u2):
    found = False
    for (rid, fx, ov) in rows:
        if tileId == rid:
            v = fx
            if v == 0x8000: v = addflag(u2, 0x8000)
            found = True; u2 = v
        if found and list3[0] == 99999: break
        if ov != 0:
            for k in range(4):
                if list3[k] == rid:
                    u2 = addflag(u2, fx); break
    return u2, found
def run(bucket, paths):
    st = collections.Counter(); perbit = collections.Counter(); permap = collections.Counter()
    pairs = collections.Counter(); ex = []; shifted_used = collections.Counter()
    for path in paths:
        name = os.path.basename(path)
        for line in open(path, encoding='latin-1'):
            f = line.rstrip('\r\n').split('\t')
            if len(f) < 4 or not f[0].strip().lstrip('-').isdigit(): st['skipped lines'] += 1; continue
            st['hexes'] += 1
            tileId, u2 = int(f[1]), int(f[2])
            list3 = [int(x) for x in f[3].split(',') if x.strip()]
            assert len(list3) == 4, (name, f[0], f[3])
            for x in [tileId] + [y for y in list3 if y != 99999]:
                if x in shift: shifted_used[x] += 1
            if list3[0] == 99999 and any(x != 99999 for x in list3[1:]): st['list3[0] sentinel but later slot set'] += 1
            r, found = recompute(tileId, list3, u2)
            if not found: st['base tile id not in TILEINFO'] += 1
            # non-vacuity controls: how often the overlay / 0x8000 arms actually decide the result
            base_fx = byId[tileId][1] if tileId in byId else None
            if base_fx == 0x8000: st['control: base TerrFx is 0x8000 (keeps loaded u2 | 0x8000)'] += 1
            if r != base_fx: st['control: recompute != base TerrFx alone (overlay or 0x8000 arm decided)'] += 1
            if recompute(tileId, [99999] * 4, u2)[0] != u2: st['control: recompute WITHOUT overlays != loaded'] += 1
            if any(x != 99999 for x in list3): st['control: hexes with at least one overlay'] += 1
            if r != u2:
                st['DIFF hexes'] += 1; permap[name] += 1; pairs[(u2, r)] += 1
                d = u2 ^ r
                for b in range(32):
                    if d >> b & 1: perbit[(hex(1 << b), 'loaded-only' if u2 >> b & 1 else 'recompute-only')] += 1
                ex.append((name, f[0], tileId, list3, u2, r, hex(d)))
    print('==== bucket', bucket, 'files', len(paths))
    for k, v in sorted(st.items()): print(' ', k, v)
    print('  hexes using a TILEINFO id whose strtok parse differs:', dict(shifted_used))
    print('  per-bit:', sorted(perbit.items()))
    print('  per-map:', sorted(permap.items(), key=lambda kv: -kv[1])[:300])
    print('  (loaded,recomputed) pairs:', sorted(pairs.items(), key=lambda kv: -kv[1])[:60])
    print('  differing hexes (map, hex, tileId, list3, loaded, recomputed, xor):')
    for e in ex[:400]: print('   ', e)
    if len(ex) > 400: print('    ...', len(ex) - 400, 'more')
    return st
s = run('SCENARIO', sorted(glob.glob(os.path.join(data, 'SCENARIO/*.MHX'))))
assert s['hexes'] == 615462, s['hexes']
run('SAVEGAME', sorted(glob.glob(os.path.join(data, 'SAVEGAME/*.MHX'))))
