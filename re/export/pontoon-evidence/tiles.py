import re
def sub(text):
    if text=='': return None
    out=[]; parts=text.split(',')
    for k in range(4):
        p=parts[k] if k<len(parts) else ''
        kept=''.join(ch for ch in p if ch.isdigit() or ch=='-')
        try: out.append(int(kept))
        except: out.append(0)
    return out
def atoi(s):
    m=re.match(r'\s*[-+]?\d+',s); return int(m.group()) if m else 0
def load():
    rows=[]; byid={}
    for l in open('/Users/aaymeloglu/git/cwg2/iso/CWG2DATA/SPREAD/TILEINFO.TXT',encoding='latin1'):
        c=l.rstrip('\r\n').split('\t')
        i=atoi(c[0])
        if not (0<i<10000): continue
        g=lambda k: c[k] if k<len(c) else ''
        r=dict(id=i,mask=atoi(g(1)),desc=g(2),pattern=atoi(g(6)),base=sub(g(7)) or [99]*4,ov=atoi(g(8)),
               road=sub(g(9)) or [5555555]*4,coast=atoi(g(10)),stream=sub(g(11)) or [5555555]*4,
               rail=sub(g(12)) or [5555555]*4,wall=atoi(g(13)),fort=atoi(g(14)))
        byid.setdefault(i,len(rows)); rows.append(r)
    return rows,byid
def dig(v): return [(v//10**(6-i))%10 for i in range(7)]
def m(p,a,dec=False,tile=False):
    P=dig(p);A=dig(a)
    for i in range(7):
        v=A[i]-dec
        if P[i]!=9 and (tile or v!=9) and P[i]!=v: return False
    return True
