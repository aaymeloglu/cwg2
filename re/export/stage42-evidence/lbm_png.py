#!/usr/bin/env python3
"""Decode a PBM (chunky) .LBM to an indexed PNG, or load it for scripts.
usage: lbm_png.py IN.LBM OUT.png"""
import struct, sys
from PIL import Image

def load(path):
    d = open(path, "rb").read()
    assert d[:4] == b"FORM" and d[8:12] == b"PBM "
    i, w, h, comp, pal, body = 12, 0, 0, 0, None, None
    while i < len(d):
        cid, n = d[i:i+4], struct.unpack(">I", d[i+4:i+8])[0]
        c = d[i+8:i+8+n]
        if cid == b"BMHD":
            w, h = struct.unpack(">HH", c[:4]); comp = c[10]
        elif cid == b"CMAP":
            pal = c
        elif cid == b"BODY":
            body = c
        i += 8 + n + (n & 1)
    if comp == 1:
        out, j = bytearray(), 0
        while len(out) < w * h and j < len(body):
            b = body[j]; j += 1
            if b < 128: out += body[j:j+b+1]; j += b + 1
            elif b > 128: out += bytes([body[j]]) * (257 - b); j += 1
        px = bytes(out[:w*h])
    else:
        px = body[:w*h]
    return w, h, px, pal

if __name__ == "__main__":
    w, h, px, pal = load(sys.argv[1])
    im = Image.frombytes("P", (w, h), px); im.putpalette(pal); im.save(sys.argv[2])
