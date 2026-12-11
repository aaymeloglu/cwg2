#!/usr/bin/env python3
"""Attribute the #116 sweep difference (Stage 54 lane ai). Needs the build with s54trace_116.patch applied
(lines marked S54TRACE): the driver prints a ROUTED line for every computer order of a routed unit it sees,
and CWG2_S54_OLD116 restores the pre-#116 behaviour (the planner drops a routed unit's move orders, the
driver runs its other orders). With CWG2_S54_OLD116 the full sweep reproduces the #267 sweep byte for byte
(checked separately). Outside a routed unit's order the two builds run the same code, so a run with no
ROUTED line cannot change. For each campaign/side whose lines differ from the #267 sweep, this runs the new
rule up to the first differing battle and reports its first ROUTED order and the count, and how many of
those orders the old rule would have run (move orders it dropped instead).
Usage: attribute_s54_ai_116.py BEFORE.log AFTER.log"""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
data = '/Users/aaymeloglu/git/cwg2/iso/CWG2DATA'
MOVES = {'0x2', '0x9', '0x4c'}  # kMoveToCombatLine, kMoveToScoredHex, kMoveAdjacent
def runs(path):
    out, cur = {}, None
    for l in open(path):
        l = l.rstrip('\n')
        if l.startswith('== '): cur = l[3:]; out[cur] = []
        elif cur: out[cur].append(l)
    return out
base, new = runs(sys.argv[1]), runs(sys.argv[2])
def one(key):
    b, w = base[key], new[key]
    n = next(i for i in range(max(len(b), len(w))) if i >= len(b) or i >= len(w) or b[i] != w[i]) + 1
    camp, side = key.rsplit('_', 1)
    p = subprocess.run(['./build/cwg2', '--data', data, '--campaign', camp, '--side', side, '--max-battles', str(n)],
                       env=dict(os.environ, CWG2_S54_TRACE='1'), capture_output=True, text=True)
    r = [l for l in p.stderr.splitlines() if l.startswith('ROUTED')]
    ran = [l for l in r if l.split()[4].split('=')[1] not in MOVES]
    if not r: return f'{key} first differing battle {n}: NO ROUTED ORDER -- UNATTRIBUTED'
    return (f'{key} first differing battle {n}: {len(r)} routed orders ({len(ran)} the old rule ran, '
            f'{len(r) - len(ran)} it dropped); first: {r[0]}' + (f'; first the old rule ran: {ran[0]}' if ran else ''))
changed = [k for k in base if base[k] != new.get(k)]
print(f'{len(changed)} of {len(base)} runs differ')
with ThreadPoolExecutor(10) as ex:
    for line in ex.map(one, changed): print(line)
