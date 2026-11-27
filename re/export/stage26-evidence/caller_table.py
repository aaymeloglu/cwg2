# Table of every call site of 00412950 (bytes: disasm.py --xref) with its containing function, that function's
# direct callers (callgraph.txt) and the Stage 26 classification.
import os, bisect, collections
R='/Users/aaymeloglu/git/cwg2/re/export/'
names={f[:8]:f[9:-2] for f in os.listdir(R+'decomp') if f.endswith('.c')}
starts=sorted(int(a,16) for a in names)
up=collections.defaultdict(set)
for l in open(R+'callgraph.txt'):
    a=l.split()
    if len(a)==2: up[a[1]].add(a[0])
sites=[int(l.split()[-1],16) for l in open(R+'stage26-evidence/xref-412950.txt') if l.startswith('call')]
ED='editor-only (sole route 004159f0, g_EditorMode != 0 at 4166a5 / 417100)'
BT='battle-time terrain edit, commit-gated (also an editor tool)'
SH='shared pattern helper: editor tools, and battle-time under 00410550/00410760 via 004995a0; commit-gated'
cat={'0040ca10':BT+' [fort half; 0040c920 combat tail, 004bc390 engineer; called with commit=1 even from the probes 004bbbc0/004bbf30/00437750]',
 '0040d710':BT+' [fort half]','004100d0':BT+' [sets u2 0x80000]','004102b0':BT+' [abatis strip; ported Stage 21]',
 '00410550':BT+' [engineer action 0]','00410760':BT+' [engineer action 1]',
 '00411380':SH,'00411660':SH,'004118b0':SH,'00411a40':SH,
 '00412b90':'ALL-CELLS WRAPPER (100x100); see its own 13 callers below',
 '004161e0':'editor-only: site 41664b, gates [0x4ffa08] != 0 (4163fb) and g_EditorMode != 0 (416408); clicked hex, after 00408b70',
 '00417610':'editor-only: tool 0x10 of 004159f0; moves selected unit (+0x8c at 417733), gate [0x7d0cdc] == 0 (417739); old cell then new cell',
 '004974c0':'battle-time placement: old-cell rebuild after +0x8c <- -1 (ported: unit leaves hex)',
 '00497550':'battle-time placement (ported: placeUnitInRosterOrder)',
 '004c0320':'battle-time placement: reinforcement arrival (ported: arriveReinforcements)'}
print('%-9s %-9s %-28s %s'%('site','function','name','class / direct callers'))
for s in sites:
    f='%08x'%starts[bisect.bisect_right(starts,s)-1]
    print('%08x  %s %-28s %s\n%21s<- %s'%(s,f,names[f],cat.get(f,ED),'',' '.join(sorted(up[f]))))
print('\ncall sites of 00412b90 (all cells):')
w={'0040556f':'scenario load (loader_ReadNscScenario, after the file loop)','00405a1d':'scenario load (004057a0, same shape; no .UDT read in it)',
 '00405df9':'load variant 00405c20 (no caller in callgraph; not chased)','0040c492':'save load (save_ReadGameIniSet)',
 '004112e3':'editor (menu 0x9cba random terrain, 004112a0)','00412595':'editor/new map init (00412560)','004127f6':'00412650 (no caller in callgraph; reads an .MHX at 412731; not chased)',
 '0045b9cf':'editor (map label dialog)','0045bb76':'editor (label delete, via 004159f0)','0046c7d0':'BATTLE-TIME: unit deletion 0046c670',
 '0047028e':'editor (scenario edit dialog)','004d1d84':'BATTLE-TIME: menu 0x9cc3 Undo (restores the unit record, then all cells)','004dc118':'editor (edit-unit dialog 004db850)'}
for l in open(R+'stage26-evidence/xref-412b90.txt'):
    if l.startswith('== calls of 00413d10'): break
    if l.startswith('call'):
        s=l.split()[-1]; f='%08x'%starts[bisect.bisect_right(starts,int(s,16))-1]
        print('%s  %s %-28s %s'%(s,f,names[f],w.get(s,'?')))
