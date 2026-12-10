# Lists every absolute 32-bit operand in [lo, hi). The containing instruction is found by a backward
# search and can be misdecoded (e.g. 45a903's `add [edi*4+0x7d0fb0], eax` showed as `45a905 mov ebp`):
# check each hit's site with disasm.py.
import sys, struct
sys.path.insert(0, "/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence")
import disasm
lo, hi = int(sys.argv[1],16), int(sys.argv[2],16)
n, s, vsz, raw, rsz = disasm.secs[0]
code = disasm.data[raw:raw+rsz]
for i in range(len(code)-4):
    v = struct.unpack_from("<I", code, i)[0]
    if not (lo <= v < hi): continue
    best = None
    for back in range(1, 8):
        st = i-back
        ins = next(disasm.md.disasm(code[st:st+16], s+st), None)
        if ins and ins.size > back and ("%x" % v) in ins.op_str:
            best = ins; break
    if best:
        print("%08x  %s %s" % (best.address, best.mnemonic, best.op_str))
    else:
        print("%08x  ?? %08x" % (s+i, v))
