# every instruction with a memory operand disp 0xac in functions that also reference the roster base [0x7d0fc0]
import sys,os,bisect,importlib.util,capstone
from capstone import x86
R='/Users/aaymeloglu/git/cwg2/re/export/'
spec=importlib.util.spec_from_file_location('d',R+'stage15-evidence/disasm.py'); d=importlib.util.module_from_spec(spec)
av=sys.argv; sys.argv=['x','--none']
try: spec.loader.exec_module(d)
except BaseException: pass
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32); md.detail=True
fn=sorted((int(f[:8],16),f[9:-2]) for f in os.listdir(R+'decomp') if f.endswith('.c') and all(c in '0123456789abcdef' for c in f[:8]))
for k,(st,name) in enumerate(fn[:-1]):
    en=fn[k+1][0]
    if en-st>0x8000: continue
    ins=list(md.disasm(d.data[d.off(st):d.off(st)+(en-st)],st))
    roster=any(op.type==x86.X86_OP_MEM and (op.mem.disp&0xffffffff)==0x7d0fc0 for x in ins for op in x.operands)
    if not roster: continue
    hits=[x for x in ins for op in x.operands if op.type==x86.X86_OP_MEM and op.mem.disp==0xac and op.mem.base!=x86.X86_REG_ESP]
    if hits:
        print('== %08x %s'%(st,name))
        for x in hits: print('   %08x  %s %s'%(x.address,x.mnemonic,x.op_str))
