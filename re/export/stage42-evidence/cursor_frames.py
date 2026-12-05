#!/usr/bin/env python3
"""Render MOUSE02.LBM cursor frames 0..12 (input_LoadCursors 0044f3f0 cell layout: 32x32 cells, 20 per row,
from y=104) to a PNG, to read which frame a cursor id shows. usage: cursor_frames.py MOUSE02.LBM out.png"""
import struct, sys
from PIL import Image
def load(path):
    d = open(path,'rb').read()
    assert d[:4]==b'FORM'
    kind=d[8:12]; p=12; w=h=0; comp=0; pal=None; body=None; planes=8
    while p < len(d):
        cid=d[p:p+4]; n=struct.unpack('>I',d[p+4:p+8])[0]; c=d[p+8:p+8+n]
        if cid==b'BMHD': w,h=struct.unpack('>HH',c[:4]); planes=c[8]; comp=c[10]
        elif cid==b'CMAP': pal=c
        elif cid==b'BODY': body=c
        p+=8+n+(n&1)
    out=bytearray(); i=0
    if comp==1:
        while i<len(body) and len(out)<w*h*2:
            b=body[i]; i+=1
            if b<128: out+=body[i:i+b+1]; i+=b+1
            elif b>128: out+=bytes([body[i]])*(257-b); i+=1
    else: out=bytearray(body)
    assert kind==b'PBM ', kind
    rowb = w + (w&1)
    px=bytearray()
    for y in range(h): px+=out[y*rowb:y*rowb+w]
    img=Image.frombytes('P',(w,h),bytes(px)); img.putpalette(pal[:768]); return img
img=load(sys.argv[1])

out=Image.new('RGB',(13*36,40),(255,0,255))
for f in range(13):
    x=(f%20)*32; y=104+(f//20)*32
    out.paste(img.crop((x,y,x+32,y+32)).convert('RGB'),(f*36,4))
out=out.resize((out.width*3,out.height*3),Image.NEAREST)
out.save(sys.argv[2])
