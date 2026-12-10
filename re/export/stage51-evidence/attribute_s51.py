#!/usr/bin/env python3
"""Attribute a sweep difference (Stage 51 lane A). Runs one campaign/side up to its first diverging battle twice
in a temporarily instrumented build (s51trace.patch beside this script, lines marked S51TRACE; apply it,
build, run, then revert): once with the old rule (env OLDENV
set) and once with the new, tracing every AI dispatch (with its move range) and every executed move or retreat.
Reports the first differing trace line, the AI decision it belongs to, and how that decision's move range differs.
OLDENV is CWG2_S51_OLD (moveCost without the ladder, #258) or CWG2_S51_OLD266 (the retreat steps straight
to the found hex, #266). Usage: attribute_s51.py OLDENV CAMPAIGN SIDE N"""
import os, re, subprocess, sys
oldenv, camp, side, n = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
data = '/Users/aaymeloglu/git/cwg2/iso/CWG2DATA'
KEEP = ('MOVE', 'RETREAT', 'RSTEP', 'AI ', 'RANGE')
SIDE = ('RANGE', 'RETREAT!', 'RSTEP')  # reported, not compared
def run(extra):
    env = dict(os.environ, CWG2_S51_TRACE='1', CWG2_S51_DUMP='1', **extra)
    p = subprocess.run(['./build/cwg2', '--data', data, '--campaign', camp, '--side', side, '--max-battles', n],
                       env=env, capture_output=True, text=True)
    return [l for l in p.stderr.splitlines() if l.startswith(KEEP)]
def norm(l): return re.sub(r' range=\d+ refused=\d+', '', l.replace('!LADDER', ''))
old, new = run({oldenv: '1'}), run({})
O = [l for l in old if not l.startswith(SIDE)]
N = [l for l in new if not l.startswith(SIDE)]
i = 0
while i < min(len(O), len(N)) and norm(O[i]) == norm(N[i]): i += 1
print(f'{camp}_{side} battles={n}: first difference at event {i}')
print('  old:', O[i] if i < len(O) else '<end>')
print('  new:', N[i] if i < len(N) else '<end>')
flagged = [l for l in O[:i + 1] if '!' in l or ('refused=' in l and 'refused=0' not in l)]
# new-run retreats that did not take exactly one step to the found hex with the MP unchanged (#266)
steps, odd, k = 0, [], 0
for l in new:
    if l.startswith('RSTEP'): steps += 1; continue
    if l.startswith('RETREAT!'): odd.append(l); continue
    if l.startswith('RETREAT '):
        if steps != 1 and not (odd and odd[-1].split()[2] == l.split()[2]): odd.append(l + f' steps={steps}')
        steps = 0
    if not l.startswith(SIDE):
        k += 1
        if k > i + 1: break
print('  new-run retreats off the one-step path up to it:', len(odd), *(['   ' + l for l in odd[-3:]]), sep='\n')
print('  old flagged events up to it:', len(flagged), *(['   ' + l for l in flagged[-2:]]), sep='\n')
# the AI decision governing the differing event, with both move ranges
def decision(lines, k):
    nonr = -1
    for j, l in enumerate(lines):
        if l.startswith(SIDE): continue
        nonr += 1
        if nonr == k: break
    for a in range(j, -1, -1):
        if lines[a].startswith('AI '):
            r = lines[a + 1] if a + 1 < len(lines) and lines[a + 1].startswith('RANGE') else 'RANGE'
            return lines[a], dict(tuple(map(int, t.split(':'))) for t in r.split()[1:])
    return None, {}
da, ra = decision(old, i); db, rb = decision(new, i)
print('  decision old:', da); print('  decision new:', db)
only_old = sorted(set(ra) - set(rb)); only_new = sorted(set(rb) - set(ra))
costs = sorted(h for h in set(ra) & set(rb) if ra[h] != rb[h])
print('  range only old:', only_old, ' only new:', only_new, ' cost changed:', [(h, ra[h], rb[h]) for h in costs])
