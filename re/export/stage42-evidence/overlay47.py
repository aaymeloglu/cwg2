#!/usr/bin/env python3
"""Draw the pinned Armory geometry (screen coords) over a halved oracle capture.
Screen = capture + (DX, DY) (cap_align.py). usage: overlay47.py HALVED.png OUT.png [DX DY]"""
import sys
from PIL import Image, ImageDraw
im = Image.open(sys.argv[1]).convert("RGB")
DX, DY = (int(sys.argv[3]), int(sys.argv[4])) if len(sys.argv) > 4 else (3, 2)
S = 3
im = im.resize((im.width * S, im.height * S), Image.NEAREST)
d = ImageDraw.Draw(im)
def box(x, y, w, h, c):
    d.rectangle([(x - DX) * S, (y - DY) * S, (x - DX + w) * S - 1, (y - DY + h) * S - 1], outline=c)
def pt(x, y, c):
    d.line([((x - DX) * S, (y - DY) * S), ((x - DX) * S + 6, (y - DY) * S)], fill=c, width=2)
for s in range(12):
    cx, cy = 0x18 + (s % 3) * 0xcc, 0x12 + (s // 3) * 0x55
    box(cx, cy, 183, 57, "red")                    # sprite 0 card frame
    box(cx + 4, cy + 4, 174, 22, "cyan")           # WEAP_BIG cell
    box(cx + 5, cy + 0x1e, 0x71 - 5, 9, "yellow")  # name, clipped at +0x71
    box(cx + 8, cy + 0x2a, 40, 9, "magenta")       # "Avail: %d"
    pt(cx + 0x6f, cy + 0x1e, "lime"); pt(cx + 0x6f, cy + 0x2a, "lime")  # "$"
    box(cx + 0x88 - 12, cy + 0x1e, 12, 9, "orange"); box(cx + 0x88 - 12, cy + 0x2a, 12, 9, "orange")
    box(cx + 0x8e + 2, cy + 0x1c + 2, 0x21, 10, "white"); box(cx + 0x8e + 2, cy + 0x1c + 0xe, 0x21, 10, "white")
    box(cx + 0x69 - 10, cy + 0x27, 15, 12, "blue")  # pips (right-to-left from +0x69)
for k in range(4): box(0x52 + 0x1b * k, 0x159, 26, 22, "red")
box(5, 0x159, 35, 22, "red"); box(600, 0x159, 35, 22, "red")
box(0xcb, 0x158, 174, 22, "cyan"); box(0x18b + 2, 0x158 + 2, 0x21, 10, "white"); box(0x18b + 2, 0x158 - 3 + 0xe, 0x21, 10, "white")
box(0x1ba, 0x170, 63, 71, "red"); box(0x1fc, 0x170, 65, 60, "red"); box(0x23e, 0x170, 63, 71, "red")
for sx, px in ((5, 0x15), (0x68, 0x79), (0xcb, 0xdd)):
    box(sx, 0x171, 13, 58, "orange"); box(px, 0x171, 71, 58, "red"); box(px, 0x171, 43, 54, "cyan")
    box(px, 0x1ac, 0x60, 10, "yellow")
    for i in range(5): box(px + 0x2e, 0x171 + 0x2b - 0xb * i, 18, 10, "magenta")  # sabres x+0x2e, first y+0x2b
for lx in (7, 106, 205): box(lx, 371, 9, 52, "blue")
box(0x124, 0x16f, 145, 60, "red")
for x, y in ((0x127, 0x173), (0x127, 0x185), (0x127, 0x196)): box(x, y, 28, 17, "white")
for x in (0x144, 0x160, 0x17c, 0x197): box(x, 0x173, 20, 52, "cyan")
for x in (0x159, 0x175, 0x191): box(x, 0x173, 3, 52, "yellow")
box(0x124, 0x177, 18, 8, "lime"); box(0x12e, 0x19e, 18, 8, "lime"); box(0x197, 0x19f, 24, 8, "lime")
box(0x1ac, 0x19e - 41, 4, 42, "orange")
box(0x144, 0x1ac, 80, 8, "yellow")
box(0x1dc, 0x165, 0x254 - 0x1dc, 10, "white")       # "Purchase:" centred
box(0x1bc, 0x1ac, 0x1f6 - 0x1bc, 10, "white")       # money, right-aligned to 0x1f6
box(0x1fc, 0x1ac, 60, 8, "lime")                    # trade-in, 10 cells of 6
box(0x240, 0x1ac, 0x27a - 0x240, 10, "white")       # full-supply cost
box(600, 0x1b9, 35, 18, "red")                      # done
im.save(sys.argv[2])
