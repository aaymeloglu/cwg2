# Walk callgraph.txt upward from every caller of 00412950; print chains to roots (names from decomp filenames).
import os, collections, sys
R='/Users/aaymeloglu/git/cwg2/re/export/'
names={f[:8]:f[9:-2] for f in os.listdir(R+'decomp') if f.endswith('.c')}
up=collections.defaultdict(set)
for l in open(R+'callgraph.txt'):
    a=l.split()
    if len(a)==2: up[a[1]].add(a[0])
def nm(a): return a+':'+names.get(a,'?')
direct=sorted(up['00412950'])
print(len(direct),'direct callers')
for d in direct:
    print('==',nm(d))
    seen={d}; frontier=[d]; depth=0
    while frontier and depth<6:
        nxt=[]
        for f in frontier:
            for c in sorted(up[f]):
                if c not in seen:
                    seen.add(c); nxt.append(c)
        depth+=1
        if nxt: print('   L%d:'%depth,' '.join(nm(x) for x in nxt[:14]),'...' if len(nxt)>14 else '')
        frontier=nxt
