#!/usr/bin/env python3
"""Every occurrence of a phase id as a little-endian dword in .text, .data and .rdata, with the 6 bytes before
it so each site can be classified (68 = push imm32; b8..bf = mov reg,imm32; 81 3d <5f3dc0> = cmp
[g_CurrentPhase],imm32; c7 05 <5f3dc0> = mov [g_CurrentPhase],imm32; anything else = operand/data). (bytes)
usage: phase_imm_scan.py PHASE_HEX...   (e.g. 3d9 3d8)"""
import sys, struct
EXE = "/Users/aaymeloglu/.wine-cwg2/drive_c/game/Cwg2.exe"
d = open(EXE, "rb").read()
pe = struct.unpack_from("<I", d, 0x3c)[0]
nsec = struct.unpack_from("<H", d, pe + 6)[0]
opt = struct.unpack_from("<H", d, pe + 20)[0]
base = struct.unpack_from("<I", d, pe + 52)[0]
secs = []
for i in range(nsec):
    o = pe + 24 + opt + 40 * i
    name = d[o:o + 8].rstrip(b"\0").decode()
    vs, va, rs, rp = struct.unpack_from("<IIII", d, o + 8)
    if name in (".text", ".data", ".rdata"):
        secs.append((name, va, d[rp:rp + rs]))
for ph in (int(a, 16) for a in sys.argv[1:]):
    pat = struct.pack("<I", ph)
    for name, va, blob in secs:
        i = blob.find(pat)
        while i >= 0:
            pre = blob[max(0, i - 6):i]
            if pre[-1:] == b"\x68":
                kind = "push"
            elif pre[-1:] and 0xb8 <= pre[-1] <= 0xbf:
                kind = "mov reg"
            elif pre[-6:-4] == b"\x81\x3d":
                kind = "cmp [%08x]" % struct.unpack_from("<I", pre, 2)[0]
            elif pre[-6:-4] == b"\xc7\x05":
                kind = "mov [%08x]" % struct.unpack_from("<I", pre, 2)[0]
            else:
                kind = "other"
            print("%x %s %08x  pre=%s  %s" % (ph, name, base + va + i, pre.hex(" "), kind))
            i = blob.find(pat, i + 1)
