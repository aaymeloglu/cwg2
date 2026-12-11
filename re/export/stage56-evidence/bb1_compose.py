import sys
sys.path.insert(0, "/Users/aaymeloglu/git/cwg2/re/export/stage42-evidence")
from lbm_png import load
P="/Users/aaymeloglu/git/cwg2/iso/CWG2DATA/PICS/"
mw,mh,m,_=load(P+"MOUSE01.LBM"); sw,sh,s,_=load(P+"SCRNPART.LBM")
def compose(bgx, ox, oy, icons):
    # window canvas 0x6f x 0x17 from SCRNPART (bgx,0x32), then keyed cuts at (3/0x28/0x4d, 2)
    W,H=0x6f,0x17
    c=[[s[(0x32+y)*sw+bgx+x] if x<W else -1 for x in range(W+6)] for y in range(H)]
    for dx,(cx,cy,w,h) in zip((3,0x28,0x4d),icons):
        for j in range(h):
            for i in range(w):
                p=m[(cy+j)*mw+cx+i]
                if p: c[2+j][dx+i]=p
    # compare against strip: window origin at strip (ox,oy)
    mis=0;tot=0
    for y in range(H):
        for x in range(W+6):
            if c[y][x]<0: continue
            sx,sy=ox+x,oy+y
            if sy<418 or sy>=440: continue
            tot+=1
            if s[sy*sw+sx]!=c[y][x]: mis+=1
    return mis,tot
normal=[(0x61,0x3d,0x24,0x13),(0x85,0x3d,0x24,0x13),(0xa9,0x3d,0x24,0x13)]
for bgx in (3,0x1c3):
    best=min((compose(bgx,ox,oy,normal)[0],ox,oy) for ox in range(445,454) for oy in range(414,420))
    print("bg",hex(bgx),"best (mis,ox,oy)",best, "tot", compose(bgx,best[1],best[2],normal)[1])
    print("  at (449,416):",compose(bgx,449,416,normal))
# mismatch map at (449,416) bg 3
bgx=3;W,H=0x6f,0x17
c=[[s[(0x32+y)*sw+bgx+x] if x<W else -1 for x in range(W+6)] for y in range(H)]
for dx,(cx,cy,w,h) in zip((3,0x28,0x4d),normal):
    for j in range(h):
        for i in range(w):
            p=m[(cy+j)*mw+cx+i]
            if p: c[2+j][dx+i]=('I',p)
for y in range(2,H):
    line=""
    for x in range(W+6):
        v=c[y][x]; sp=s[(416+y)*sw+449+x]
        if v==-1: line+=" "; continue
        icon=isinstance(v,tuple); vv=v[1] if icon else v
        line+= ("." if icon else "-") if vv==sp else ("X" if icon else "o")
    print(line)
# is strip bg just bar-tiled rows? find any SCRNPART wood row offset matching non-icon pixels
