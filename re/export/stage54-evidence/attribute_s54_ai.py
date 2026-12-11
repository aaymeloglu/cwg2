#!/usr/bin/env python3
"""Attribute the #267 sweep difference (Stage 54 lane ai). Needs the build with s54trace.patch applied
(lines marked S54TRACE): nearestHexInRange computes both the new pick (#267: nearest, then nearest the tie hex, then lowest id) and
the old one (first in unordered_map iteration order), prints a TIE line whenever they differ, and returns
the old pick when CWG2_S54_OLD is set. With CWG2_S54_OLD the full sweep reproduces the Stage 53 baseline
byte for byte (checked separately), so the only behavioural difference between the two rules is the value
returned at a TIE. For each campaign/side whose sweep lines differ, this runs the old rule up to the first
differing battle and reports its first TIE (and the AI call it belongs to): the runs are identical up to it.
It also runs the new rule and checks that its first TIE is the same call.
Usage: attribute_s54_ai.py BASELINE.log NEW.log"""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
data = '/Users/aaymeloglu/git/cwg2/iso/CWG2DATA'
def runs(path):
    out, cur = {}, None
    for l in open(path):
        l = l.rstrip('\n')
        if l.startswith('== '): cur = l[3:]; out[cur] = []
        elif cur: out[cur].append(l)
    return out
base, new = runs(sys.argv[1]), runs(sys.argv[2])
def trace(camp, side, n, old):
    env = dict(os.environ, CWG2_S54_TRACE='1', **({'CWG2_S54_OLD': '1'} if old else {}))
    p = subprocess.run(['./build/cwg2', '--data', data, '--campaign', camp, '--side', side, '--max-battles', str(n)],
                       env=env, capture_output=True, text=True)
    ls = [l for l in p.stderr.splitlines() if l.startswith(('TIE', 'AI '))]
    for i, l in enumerate(ls):
        if l.startswith('TIE'):
            ctx = next((ls[j] for j in range(i - 1, -1, -1) if ls[j].startswith('AI ')), '?')
            return ctx, l, sum(1 for x in ls if x.startswith('TIE'))
    return None, None, 0
def one(key):
    b, w = base[key], new[key]
    n = next(i for i in range(max(len(b), len(w))) if i >= len(b) or i >= len(w) or b[i] != w[i]) + 1
    camp, side = key.rsplit('_', 1)
    oc, ot, on = trace(camp, side, n, True)
    nc, nt, _ = trace(camp, side, n, False)
    same = ot is not None and nt is not None and oc == nc and ot.split()[1:] == nt.split()[1:]
    return (f'{key} first differing battle {n}: ' + (f'first TIE at {oc}: {ot} ({on} TIE calls up to battle {n}); '
            f'new run\'s first TIE {"the same" if same else "DIFFERS: " + str(nc) + " " + str(nt)}'
            if ot else 'NO TIE -- UNATTRIBUTED'))
changed = [k for k in base if base[k] != new.get(k)]
print(f'{len(changed)} of {len(base)} runs differ')
with ThreadPoolExecutor(10) as ex:
    for line in ex.map(one, changed): print(line)
