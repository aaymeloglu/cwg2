# usage: site_ctx.py BEFORE AFTER VA [VA...]  -- print the instruction containing each VA with context,
# disassembling from the start of the containing function (function starts from re/export/decomp filenames).
import sys, os, bisect, importlib.util
R='/Users/aaymeloglu/git/cwg2/re/export/'
spec=importlib.util.spec_from_file_location('d',R+'stage15-evidence/disasm.py'); d=importlib.util.module_from_spec(spec)
sys_argv=sys.argv; sys.argv=['x','--none']
try: spec.loader.exec_module(d)
except SystemExit: pass
sys.argv=sys_argv
fn=sorted((int(f[:8],16),f[9:-2]) for f in os.listdir(R+'decomp') if f.endswith('.c'))
starts=[a for a,_ in fn]
B,A=int(sys.argv[1]),int(sys.argv[2])
for s in sys.argv[3:]:
    va=int(s,16); i=bisect.bisect_right(starts,va)-1
    st,name=fn[i]; en=starts[i+1] if i+1<len(starts) else st+0x4000
    ins=list(d.md.disasm(d.data[d.off(st):d.off(st)+(en-st)],st))
    k=next((j for j,x in enumerate(ins) if x.address<=va<x.address+x.size),None)
    print('== %08x in %08x %s'%(va,st,name))
    if k is None: print('   (not decoded)'); continue
    for x in ins[max(0,k-B):k+A+1]:
        print('%s%08x  %s %s'%('>>' if x is ins[k] else '  ',x.address,x.mnemonic,x.op_str))
