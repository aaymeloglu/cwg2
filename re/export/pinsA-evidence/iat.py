import struct,sys
d=open("/Users/aaymeloglu/git/cwg2/gamefiles/WIN95/Cwg2.exe","rb").read()
pe=struct.unpack_from("<I",d,0x3c)[0]; opt=pe+24
base=struct.unpack_from("<I",d,opt+28)[0]
nsec=struct.unpack_from("<H",d,pe+6)[0]; optsz=struct.unpack_from("<H",d,pe+20)[0]
secs=[]
for i in range(nsec):
    o=opt+optsz+40*i; vsz,va,rsz,raw=struct.unpack_from("<IIII",d,o+8); secs.append((va,max(vsz,rsz),raw))
def off(rva):
    for va,sz,raw in secs:
        if va<=rva<va+sz: return raw+rva-va
imp=struct.unpack_from("<I",d,opt+104)[0]
o=off(imp); want={int(a,16)-base for a in sys.argv[1:]}
while True:
    oft,ts,fc,name,ft=struct.unpack_from("<IIIII",d,o)
    if name==0: break
    dll=d[off(name):d.index(b"\0",off(name))].decode()
    t=oft or ft; i=0
    while True:
        e=struct.unpack_from("<I",d,off(t)+4*i)[0]
        if e==0: break
        slot=ft+4*i
        if slot in want:
            nm=d[off(e)+2:d.index(b"\0",off(e)+2)].decode() if not e&0x80000000 else "ord%d"%(e&0xffff)
            print(hex(base+slot),dll,nm)
        i+=1
    o+=20
