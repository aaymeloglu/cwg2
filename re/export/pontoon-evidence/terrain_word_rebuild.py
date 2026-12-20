"""Compare each .MHX terrain word (field 2) with 00412950's rebuild from the tile ids."""
import glob, sys, collections
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from tiles import load
rows, byid = load()
diff = collections.Counter(); total = 0; ex = {}
for f in sorted(glob.glob(sys.argv[1] + '/SCENARIO/*.MHX')):
    for l in open(f, encoding='latin1'):
        c = l.rstrip('\r\n').split('\t')
        if len(c) < 4: continue
        try: base, u2 = int(c[1]), int(c[2])
        except ValueError: continue
        slots = [int(x) for x in c[3].split(',') if x.strip()]
        if not any(s != 99999 for s in slots): continue
        total += 1
        w, seen = u2, False
        for r in rows:
            if r['id'] == base:
                w = (u2 | 0x8000) if r['mask'] == 0x8000 else r['mask']; seen = True
            if seen and slots[0] == 99999: break
            if r['ov'] != 0:
                for s in slots:
                    if s == r['id']: w |= r['mask']; break
        if w != u2:
            k = (hex(u2), hex(w)); diff[k] += 1; ex.setdefault(k, (f.split('/')[-1], c[0]))
print('overlay hexes', total, 'rebuilt word differs', sum(diff.values()))
for k, v in diff.most_common(10): print(v, k, ex[k])
