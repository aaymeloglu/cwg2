"""#460 corpus survey: for every .UDT f22 attachment, whether a unit leads the attached org itself
(f1 == the org) and holds its commander, the attached org's level and pool, and whether every unit's
leader is its own org's commander. Usage: hq_corpus.py <CWG2DATA>; output in hq_corpus.log."""
import glob, os, sys
from collections import Counter
D = sys.argv[1]
def rows(p):
    out=[]
    with open(p, 'rb') as f:
        for line in f.read().decode('latin-1').splitlines():
            if not line.strip(): continue
            out.append(line.rstrip('\r').split('\t'))
    return out
c = Counter()
examples=[]
for udt in sorted(glob.glob(os.path.join(D,'SCENARIO','*.UDT'))):
    stem = udt[:-4]
    org = stem + '.ORG'
    if not os.path.exists(org): continue
    orgs = {}
    for r in rows(org):
        try: orgs[int(r[0])] = r
        except: pass
    units = [r for r in rows(udt) if len(r) > 22]
    att = {}
    for u in units:
        a = int(u[22])
        if a != 99999: att.setdefault(a, []).append(u)
    for a, carriers in att.items():
        c['attached_orgs'] += 1
        cmd = int(orgs[a][5]) if a in orgs else None
        hq = [u for u in units if int(u[1]) == a]
        c['hq_count_%d' % min(len(hq),2)] += 1
        for u in hq:
            same = int(u[6]) == cmd
            c['hq_leader_is_cmd' if same else 'hq_leader_not_cmd'] += 1
        # any unit at all whose leader == cmd
        for h in hq: examples.append((os.path.basename(udt), 'carrier', carriers[0][0], 'HQ', h[0], h[2]))
        pool = [x for x in orgs[a][19].replace('"', '').split(',') if x.strip() and int(x) != 99999]
        c['level%s_pool_%s' % (orgs[a][20], 'some' if pool else 'empty')] += 1
        holders = [u for u in units if int(u[6]) == cmd]
        c['holders_%d' % min(len(holders),3)] += 1
        c['carriers_%d' % min(len(carriers),3)] += 1
        for h in holders:
            c['holder_f1_is_att' if int(h[1]) == a else 'holder_f1_other'] += 1
    # own-leader consistency overall
    for u in units:
        o = int(u[1])
        if o in orgs:
            c['unit_leader_eq_own_org_cmd' if int(u[6]) == int(orgs[o][5]) else 'unit_leader_ne_own_org_cmd'] += 1
for k in sorted(c): print(k, c[k])
for e in examples: print(*e)
