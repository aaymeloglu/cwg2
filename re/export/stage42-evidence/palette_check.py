#!/usr/bin/env python3
"""Stage 42 Armory: which art the Armory blits uses the palette entries WEAP_BIG.LBM's CMAP sets to
pure green (32, 72..75). WM_CREATE decodes weappart, weappurc, weap_big into the same palette buffer
0x5f41a0, so weap_big's CMAP is the one render_SetPaletteRange(…,10,0xec) installs.
usage: palette_check.py   (reads $CWG2_DATA or the root checkout's iso)"""
import os, struct, sys
import numpy as np
sys.path.insert(0, "/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence")
from disasm import data, off
from lbm_png import load
D = os.path.join(os.environ.get("CWG2_DATA", "/Users/aaymeloglu/git/cwg2/iso"), "CWG2DATA", "PICS") + "/"
G = [32, 72, 73, 74, 75]
def img(n):
    w, h, px, pal = load(D + n + ".LBM")
    return np.frombuffer(px, np.uint8).reshape(h, w), np.frombuffer(pal, np.uint8).reshape(-1, 3).astype(int)
big, bigpal = img("WEAP_BIG")
_, partpal = img("WEAPPART")
print("entries WEAP_BIG sets differently from WEAPPART:", [i for i in range(256) if (bigpal[i] != partpal[i]).any()],
      "-> WEAP_BIG", bigpal[32].tolist())
def count(p, x, y, w, h): return int(np.isin(p[y:y+h, x:x+w], G).sum())
part, _ = img("WEAPPART")
o = off(0x004fe540)
hits = {i: count(part, *struct.unpack_from("<4i", data, o + 20 * i)) for i in range(26)}
print("WEAPPART 0x4fe540 sprites with green-index pixels:", {k: v for k, v in hits.items() if v})
print("WEAPPART figurines (y 0xbb, 0..479 x 52):", count(part, 0, 0xbb, 480, 52),
      " type cards (y 0x139, 0..519 x 52):", count(part, 0, 0x139, 520, 52))
scrn, _ = img("SCRNPART")
cells = {"plates 0x99": (0, 0x99, 0x1b3 + 0x91, 0x3c), "icons": (0x228, 0x5f, 56, 0x23 + 17),
         "meter/pips/strength": (0x260, 0x5f, 0x20, 52), "sabres": (0x1de, 0x5f, 0x4a, 10),
         "portrait plates 0x5f": (0, 0x5f, 6 * 0x45, 0x3a)}
print("SCRNPART:", {k: count(scrn, *v) for k, v in cells.items()})
for n in ("CLEADER", "ULEADER"):
    p, _ = img(n)
    print(n, "portrait grid (14 x 8 cells of 43x54):", count(p, 0, 0, 14 * 43, 8 * 54))
fonts, _ = img("FONTS")
print("FONTS rows 0..0x2c (body, small, digit strips):", count(fonts, 0, 0, 640, 0x2c))
sml, _ = img("WEAP_SML")
print("WEAP_SML:", count(sml, 0, 0, 640, 480), " WEAP_BIG:", count(big, 0, 0, 640, 480))
m, _ = img("MOUSE01")
print("MOUSE01 done cells (0x1eb,8)/(0x1eb,0x1e) 35x18:", count(m, 0x1eb, 8, 0x23, 0x12), count(m, 0x1eb, 0x1e, 0x23, 0x12))
cards = {}
for base, side in ((0, "C"), (0x104, "U")):
    for k in range(13):
        n = count(part, base + 20 * k, 0x139, 20, 52)
        if n: cards[f"{side}{k}"] = n
print("type cards with green-index pixels (side+frame):", cards, "; the Armory uses frames 0..3 only")
