#!/usr/bin/env python3
"""Render MOUSE02.LBM frames 0, 1, 8, 9 through another LBM's palette (#214). usage: cursor_frames_title.py MOUSE02.LBM TITLE.LBM out.png"""
import sys, importlib.util
from PIL import Image
spec=importlib.util.spec_from_file_location('cf',__import__('os').path.join(__import__('os').path.dirname(__file__), '..', 'stage42-evidence', 'cursor_frames.py'))
src=open(spec.origin).read().split('img=load(sys.argv[1])')[0]
ns={}; exec(src, ns)
m=ns['load'](sys.argv[1]); t=ns['load'](sys.argv[2])
pal=t.getpalette()
out=Image.new('RGB',(4*36,40),(255,0,255))
for i,f in enumerate([0,1,8,9]):
    c=m.crop(((f%20)*32,104+(f//20)*32,(f%20)*32+32,104+(f//20)*32+32)).copy(); c.putpalette(pal)
    out.paste(c.convert('RGB'),(i*36,4))
out.resize((out.width*4,out.height*4),Image.NEAREST).save(sys.argv[3])
