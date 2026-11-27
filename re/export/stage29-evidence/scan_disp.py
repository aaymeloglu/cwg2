# usage: scan_disp.py DISP(hex) FUNC_VA... : every instruction in each function with a memory operand whose disp == DISP
import sys,os,bisect,importlib.util,capstone
from capstone import x86
R='/Users/aaymeloglu/git/cwg2/re/export/'
spec=importlib.util.spec_from_file_location('d',R+'stage15-evidence/disasm.py'); d=importlib.util.module_from_spec(spec)
av=sys.argv; sys.argv=['x','--none']
try: spec.loader.exec_module(d)
except BaseException: pass
sys.argv=av
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32); md.detail=True
fn=sorted((int(f[:8],16),f[9:-2]) for f in os.listdir(R+'decomp') if f.endswith('.c') and all(c in '0123456789abcdef' for c in f[:8]))
starts=[a for a,_ in fn]
disp=int(sys.argv[1],16)
for s in sys.argv[2:]:
    va=int(s,16); k=bisect.bisect_right(starts,va)-1; st,name=fn[k]; en=starts[k+1]
    print('== %08x %s (contains %x)'%(st,name,va))
    for x in md.disasm(d.data[d.off(st):d.off(st)+(en-st)],st):
        for op in x.operands:
            if op.type==x86.X86_OP_MEM and op.mem.disp==disp and op.mem.base not in (x86.X86_REG_ESP,):
                print('   %08x  %s %s'%(x.address,x.mnemonic,x.op_str))
