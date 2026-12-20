import sys,os,bisect
sys.argv=['x','--hdr']
exec(open('/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py').read().split('if __name__')[0])
fs=sorted((int(n.split('_')[0],16),n[:-2]) for n in os.listdir('/Users/aaymeloglu/git/cwg2/re/export/decomp') if n.endswith('.c'))
st=[a for a,_ in fs]
name,va,vsz,raw,rsz=[s for s in secs if s[0]=='.text'][0]
code=data[raw:raw+rsz]
md.detail=False
hits=[]
pos=0
while pos<len(code):
    n=0
    for (addr,size,mn,op) in md.disasm_lite(code[pos:],va+pos):
        n+=size
        if mn=='mov' and op.startswith('dword ptr [') and ('+ 0x28]' in op or '+ 0x2c]' in op):
            f=fs[bisect.bisect_right(st,addr)-1][1]
            hits.append((addr,op,f))
    pos+=n if n else 1
for h in hits:
    if h[1].endswith(", 2") or "5df2c0" in h[1]:
        print('%08x %-40s %s'%h)
