#!/usr/bin/env python3
"""Halve an oracle capture (exact 2x, parity 0,0) and find its offset in the 640x480
screen by matching the WEAPPURC.LBM backdrop. usage: cap_align.py CAPTURE.png [OUT.png]"""
import sys, numpy as np
from PIL import Image
from lbm_png import load
cap = np.array(Image.open(sys.argv[1]).convert("RGB")).astype(int)[0::2, 0::2]
w, h, px, pal = load("/Users/aaymeloglu/git/cwg2/iso/CWG2DATA/PICS/WEAPPURC.LBM")
P = np.frombuffer(pal, np.uint8).reshape(-1, 3).astype(int)
bg = P[np.frombuffer(px, np.uint8).reshape(h, w)]
H, W, _ = cap.shape
best = None
for dy in range(-4, 40):
    for dx in range(-4, 20):
        # screen = cap + (dx,dy): cap pixel (x,y) shows screen (x+dx, y+dy)
        y0, x0 = max(0, -dy), max(0, -dx)
        y1, x1 = min(H, h - dy), min(W, w - dx)
        c = cap[y0:y1, x0:x1]; b = bg[y0+dy:y1+dy, x0+dx:x1+dx]
        m = (np.abs(c - b).sum(2) < 12).mean()
        if best is None or m > best[0]: best = (m, dx, dy)
print("capture %dx%d (halved); best match fraction %.3f at screen offset dx=%d dy=%d" % (W, H, *best))
if len(sys.argv) > 2: Image.fromarray(cap.astype(np.uint8)).save(sys.argv[2])
