#!/usr/bin/env python3
"""Stage 42 Armory: check by pixel, in oracle capture 47, the compact brigade strip offsets that differ
from the battle strip (MP y, supply pips, strength-bar base) and the two sheet-cut questions.
Capture 47 is an exact 2x of native; native = screen - (3, 2) (cap_align.py).
usage: verify_strip47.py CAPTURE47.png"""
import sys, numpy as np
from PIL import Image
from lbm_png import load
D = "/Users/aaymeloglu/git/cwg2/iso/CWG2DATA/PICS/"
cap = np.array(Image.open(sys.argv[1]).convert("RGB")).astype(int)[0::2, 0::2]
DX, DY = 3, 2
def sheet(n):
    w, h, px, pal = load(D + n + ".LBM")
    return np.frombuffer(px, np.uint8).reshape(h, w), np.frombuffer(pal, np.uint8).reshape(-1, 3).astype(int)
def score(sh, pal, sx, sy, w, h, x, y, keyed=True):
    """fraction of the cell's ink pixels (index != 0 when keyed) within L1 30 of the capture at screen (x,y)."""
    t = sh[sy:sy + h, sx:sx + w]; c = cap[y - DY:y - DY + h, x - DX:x - DX + w]
    m = (t != 0) if keyed else np.ones_like(t, bool)
    return round(float((np.abs(c - pal[t]).sum(2)[m] <= 30).mean()), 3)
def scan(label, sh, pal, sx, sy, w, h, x, y, keyed=True, r=2):
    res = sorted(((score(sh, pal, sx, sy, w, h, x + dx, y + dy, keyed), dx, dy)
                  for dy in range(-r, r + 1) for dx in range(-r, r + 1)), reverse=True)
    print(f"{label}: pinned ({x:#x},{y:#x}) best {res[0]}" + (f"  next {res[1]}" if len(res) > 1 else ""))
fonts, fpal = sheet("FONTS"); scrn, spal = sheet("SCRNPART")
# MP "13": FUN_004d6520 width 3 at (0x124,0x177): blank cell, then '1' at +6, '3' at +12.
scan("MP digit '1'", fonts, fpal, 6 * 1, 0x19, 6, 8, 0x124 + 6, 0x177)
scan("MP digit '3'", fonts, fpal, 6 * 3, 0x19, 6, 8, 0x124 + 12, 0x177)
# FP "28" at (0x12e,0x19e) width 3 (same as battle +10,+0x2f): control.
scan("FP digit '2' (control)", fonts, fpal, 6 * 2, 0x19, 6, 8, 0x12e + 6, 0x19e)
# men "4961" at (0x197,0x19f) width 4.
scan("men digit '4'", fonts, fpal, 6 * 4, 0x19, 6, 8, 0x197, 0x19f)
# supply pips: org f11 for Bonham's Bde. Confederate single d98 (0x26b,0x60), group d9c (0x266,0x60), 5x12 keyed.
for k in range(3):
    scan(f"pip single #{k} (right-to-left)", scrn, spal, 0x26b, 0x60, 5, 12, 0x13d - 3 * k, 0x18a)
scan("pip group after 3 singles", scrn, spal, 0x266, 0x60, 5, 12, 0x13d - 9, 0x18a)
# Strength bar: men == origMen -> 84 -> 42 one-row stamps of d84 (0x274,0x5f, 4 wide) from y 0x19e up.
col = cap[0x19e - 60 - DY:0x19e + 4 - DY, 0x1ac - DX:0x1ac + 4 - DX]
cell = spal[scrn[0x5f, 0x270:0x274]], spal[scrn[0x5f, 0x274:0x278]]
for name, ref in (("eff d80", cell[0]), ("men d84", cell[1])):
    rows = [0x19e - 60 + i for i in range(col.shape[0]) if np.abs(col[i] - ref).sum(1).max() <= 40]
    print(f"strength bar rows matching {name}: {min(rows):#x}..{max(rows):#x} ({len(rows)})" if rows else f"{name}: none")
# Leader sabres, slot 3 (004cd2b0(0x109, 0x192, v)): x 0x10b, full from y 0x19c up by 0xb, then the half.
# M.L. Bonham (LDR 1002: 70/72/68, health 99): v = trunc((4*70 + 3*(72+68)) * 0.1 * 99/99) * 10 = 700
# -> 3 full, remainder 100 > 99 -> 1 half. Confederate full d88 (0x1f0,0x5f), half d8c (0x1de,0x5f), 18x10 keyed.
for k, y in enumerate((0x19c, 0x191, 0x186)):
    scan(f"Bonham full sabre #{k}", scrn, spal, 0x1f0, 0x5f, 18, 10, 0x10b, y)
scan("Bonham half sabre", scrn, spal, 0x1de, 0x5f, 18, 10, 0x10b, 0x17b)
scan("Bonham full sabre at the half's place (control)", scrn, spal, 0x1f0, 0x5f, 18, 10, 0x10b, 0x17b, r=0)

# --- Text fonts, by pixel (render_BuildFont carve: k = c-0x20, cell (10*(k%64), row + cellH*(k//64)),
# width = rightmost ink column + 2 clamped to cellW, space (cellW>>2)+1; fonts.md). ---
def carve(row, cellH, cellW=10):
    g = {}
    for c in range(0x20, 0x7f):
        k = c - 0x20; x, y = cellW * (k % 64), row + cellH * (k // 64)
        cell = fonts[y:y + cellH, x:x + cellW]
        ink = np.where((cell != 0).any(0))[0]
        w = (cellW >> 2) + 1 if c == 0x20 else min(cellW, (ink.max() + 2) if len(ink) else 2)
        g[chr(c)] = (cell, w)
    return g
def text_score(g, s, x, y):
    """preserve-ink, no kern (the 4d5cb0 path): fraction of ink pixels matching the capture."""
    ok = tot = 0
    for ch in s:
        cell, w = g[ch]; h = cell.shape[0]
        c = cap[y - DY:y - DY + h, x - DX:x - DX + cell.shape[1]]
        m = cell != 0
        if c.shape[:2] == cell.shape:
            ok += int((np.abs(c - fpal[cell]).sum(2)[m] <= 30).sum()); tot += int(m.sum())
        x += w
    return round(ok / max(tot, 1), 3)
def centred_x(g, s, left, right): return left + ((right - left) - sum(g[ch][1] for ch in s)) // 2
body, small = carve(0, 8), carve(0x23, 9)
for name, g in (("5f28d4 row 0", body), ("5e0660 row 0x23", small)):
    best = max((text_score(g, "Purchase:", centred_x(g, "Purchase:", 0x1dc, 0x254) + dx, 0x165 + dy), dx, dy)
               for dx in range(-2, 3) for dy in range(-2, 3))
    print(f'"Purchase:" in {name}: best {best} (pinned offset 0,0)')
for name, g in (("5e0660 row 0x23", small), ("5f28d4 row 0", body)):
    best = max((text_score(g, "Avail: 13", 0x18 + 8 + dx, 0x12 + 0x2a + dy), dx, dy)
               for dx in range(-2, 3) for dy in range(-2, 3))
    print(f'card 0 "Avail: 13" in {name}: best {best}')
# Filter buttons, mode 0: sprites 5..8 (normal) at x 0x52 + 0x1b*k, y 0x159 (WEAPPART, opaque).
part, ppal = sheet("WEAPPART")
for k in range(4):
    scan(f"filter sprite {5 + k}", part, ppal, 287 + 26 * k, 0, 26, 22, 0x52 + 0x1b * k, 0x159, keyed=False, r=1)
    print(f"   same spot vs selected sprite {1 + k}:", score(part, ppal, 183 + 26 * k, 0, 26, 22, 0x52 + 0x1b * k, 0x159, keyed=False))
