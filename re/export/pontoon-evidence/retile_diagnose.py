"""Why a retiled overlay hex differs from its authored .MHX row (#333 corpus survey).

Reads the survey log the [.retile-survey] test writes (CWG2_RETILE_LOG) and, for each authored
overlay of a differing hex, lists the selector tests its own TILEINFO row fails on the authored
cell. Predicates follow re/notes/engineering.md "Overlay retile"."""
import collections, re, sys
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from tiles import load, dig, m

rows, byid = load()
trans = set()
for l in open(sys.argv[2], encoding='latin1'):
    c = l.split('\t')
    try: trans.add(int(c[0]))
    except ValueError: pass

def any_m(pats, v): return any(m(p, v) for p in pats)
def enc(d): return int(''.join(str(x) for x in d))
def stream_m(pats, code, u2):
    d = dig(code)
    if not any(all(dig(p)[i] in (d[i], 9) or d[i] == 9 for i in range(1, 7)) for p in pats): return False
    s, r = u2 & 0x20, u2 & 0x40
    for ok, c in ((s, 1), (r, 2), (s or r, 3), (s or not r, 4)):
        if ok:
            d[0] = c
            if any_m(pats, enc(d)): return True
    if s or r: return False
    d[0] = 0
    return any_m(pats, enc(d))
def base_m(t, h): return t['base'][0] == 0 or h['base'] in t['base']
def pat_m(t, h, dec=False): return m(t['pattern'], h['pattern']) or (dec and m(t['pattern'], h['pattern'], True))

def rejects(t, h):
    """The selector tests the authored row t fails on cell h, as an overlay."""
    k, u2, out = t['mask'], h['u2'], []
    def need(name, ok):
        if not ok: out.append(name)
    if k in (0x10, 0x20000):
        need('trans', (u2 | k) in trans); need('base', base_m(t, h)); need('pattern', pat_m(t, h, True))
        need('road', any_m(t['road'], h['road'])); need('fortcol', m(t['fort'], h['fort'], tile=True))
    elif k == 0x20:
        d = dig(h['stream'])
        if u2 & 2: d[0] = 5
        need('trans', (u2 | k) in trans); need('base', base_m(t, h)); need('pattern', pat_m(t, h))
        need('streamcol', any_m(t['stream'], enc(d))); need('coast', m(t['coast'], h['coast']))
    elif k == 0x40:
        need('trans', (u2 | k) in trans); need('base', base_m(t, h)); need('pattern', pat_m(t, h))
        need('stream4990e0', stream_m(t['stream'], h['stream'], u2)); need('streamcol', any_m(t['stream'], h['stream']))
    elif k == 0x80:
        need('trans', (u2 | k) in trans); need('base', base_m(t, h)); need('pattern', pat_m(t, h, True))
        need('road', any_m(t['road'], h['road'])); need('stream4990e0', stream_m(t['stream'], h['stream'], u2))
        need('rail', any_m(t['rail'], h['rail'])); need('wall', m(t['wall'], h['wall']))
        need('coastcol', m(t['coast'], h['coast'], tile=True))
    elif k in (0x100, 0x200, 0x4000):
        need('trans', u2 in trans); need('base', base_m(t, h)); need('pattern', pat_m(t, h))
        need('roadcol', any_m(t['road'], h['road'])); need('coast', m(t['coast'], h['coast']))
        need('wall', m(t['wall'], h['wall']))
        if u2 & 0x20010: need('fort', m(t['fort'], h['fort']))
        need('stream4990e0', stream_m(t['stream'], h['stream'], u2))
    elif k == 0x400:
        d = dig(h['rail'])
        if u2 & 2: d[0] = 3
        need('trans', (u2 | k) in trans); need('base', base_m(t, h)); need('pattern', pat_m(t, h))
        need('coast', m(t['coast'], h['coast'])); need('road', any_m(t['road'], h['road']))
        need('stream4990e0', stream_m(t['stream'], h['stream'], u2)); need('railcol', any_m(t['rail'], enc(d)))
    elif k == 0x800:
        need('trans', (u2 | k) in trans); need('base', base_m(t, h)); need('pattern', pat_m(t, h))
        need('stream4990e0', stream_m(t['stream'], h['stream'], u2)); need('road', any_m(t['road'], h['road']))
        need('railcol', any_m(t['rail'], h['rail']))
    elif k == 0x1000:
        need('trans', (u2 | k) in trans); need('base', base_m(t, h)); need('pattern', pat_m(t, h))
        need('road', any_m(t['road'], h['road'])); need('stream4990e0', stream_m(t['stream'], h['stream'], u2))
        need('rail', any_m(t['rail'], h['rail'])); need('coast', m(t['coast'], h['coast']))
        need('wallcol', m(t['wall'], h['wall']))
    elif k == 0x2000:
        need('base', base_m(t, h)); need('stream4990e0', stream_m(t['stream'], h['stream'], u2))
    elif k == 0x8000:
        others = u2 & 0x5f60
        need('trans', (u2 | 0x8000) in trans)
        if others: need('overlayclass', t['ov'] != 0)
        need('base', h['base'] in t['base'] or h['pattern'] != 0); need('pattern', pat_m(t, h))
        need('coast', m(t['coast'], h['coast']))
    elif k == 0x80000:
        need('base', base_m(t, h))
    else:
        out.append('no case')
    return out

def parse(line):
    f = dict(re.findall(r'(tile|pattern|base|road|coast|stream|rail|wall|fort) (\d+)', line))
    h = {k: int(v) for k, v in f.items()}
    h['u2'] = int(re.search(r'u2 0x([0-9a-f]+)', line).group(1), 16)
    h['slots'] = [int(x) for x in line.split('slots')[1].split('pattern')[0].split()]
    return h

lines = open(sys.argv[1]).read().split('\n')
summary = collections.Counter()
examples = {}
for i, l in enumerate(lines):
    if not l or l[0] in ' #': continue
    scen, hexid, kind = l.split(' ', 2)
    a, r = parse(lines[i + 1]), parse(lines[i + 2])
    reasons = []
    for s in a['slots']:
        if s == 99999: continue
        t = rows[byid[s]]
        rej = rejects(t, a)
        if rej or s not in r['slots']:
            reasons.append('%s %s: %s' % (hex(t['mask']), t['desc'].strip(), ','.join(rej) or 'passes'))
    if a['tile'] != r['tile']:  # 00411660 (the trees follow-up) chose the base tile
        t = rows[byid[a['tile']]]
        ok = (a['base'] in t['base'] or a['pattern'] != 0) and m(t['pattern'], a['pattern']) and \
            m(t['coast'], a['coast']) and t['mask'] & 1
        reasons.append('base %d %s: %s 00411660, %d chosen' % (t['id'], t['desc'].strip(), 'passes' if ok else 'fails',
                                                               r['tile']))
    key = (kind, '; '.join(reasons))
    summary[key] += 1
    examples.setdefault(key, l)
for (kind, why), n in sorted(summary.items(), key=lambda kv: (kv[0][0], -kv[1])):
    print('%5d  %-20s %s   e.g. %s' % (n, kind, why, examples[(kind, why)]))
