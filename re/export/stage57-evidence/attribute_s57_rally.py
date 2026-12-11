#!/usr/bin/env python3
"""Attribute the #302 sweep differences (Stage 57 lane rally), one change at a time. Needs the build with
s57trace_302.patch applied (lines marked S57TRACE). CWG2_S57_TRACE prints a RALLY line for every computer
Rally (result Y, B, no or refused) and for every routed order the 475bf2 test now turns into action 1
(result=noselect), and a CHARGE070 line for every computer paid-Charge 0x70 answer (result=chargediff when
the own-pool and Confederate-pool answers differ). CWG2_S57_OLD302 restores the #116 select-only gate,
CWG2_S57_OLD302C the Charge's Confederate-pool read; with both the sweep reproduces headless_sweep_s56.log
byte for byte (checked separately).
Each change only alters play at its own events: a Rally answered No or refused does what the old gate did
(select only), and a Charge whose two answers agree runs as before. So two runs that differ only by one
change can part only at that change's effective events (rally: Y, B, noselect; charge: chargediff).
For each campaign/side whose lines differ between BEFORE and AFTER, this runs AFTER's rule (ENV) to the first
differing battle n, and to n-1, and reports the effective events before battle n and in it, and the first one.
Usage: attribute_s57_rally.py BEFORE.log AFTER.log rally|charge [VAR=1 ...]   (VARs: AFTER's switches)"""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
data = '/Users/aaymeloglu/git/cwg2/iso/CWG2DATA'
before_log, after_log, change, *switches = sys.argv[1:]
EFFECTIVE = {'rally': ('result=Y', 'result=B', 'result=noselect'), 'charge': ('result=chargediff',)}[change]
env = dict(os.environ, CWG2_S57_TRACE='1', **dict(s.split('=', 1) for s in switches))
def runs(path):
    out, cur = {}, None
    for l in open(path):
        l = l.rstrip('\n')
        if l.startswith('== '): cur = l[3:]; out[cur] = []
        elif cur: out[cur].append(l)
    return out
base, new = runs(before_log), runs(after_log)
def trace(camp, side, n):
    if n == 0: return []
    p = subprocess.run(['./build/cwg2', '--data', data, '--campaign', camp, '--side', side, '--max-battles', str(n)],
                       env=env, capture_output=True, text=True)
    return [l for l in p.stderr.splitlines() if l.startswith(('RALLY', 'CHARGE070'))]
def kinds(lines):
    return ', '.join(f'{k.split("=")[1]} {sum(k in l for l in lines)}' for k in EFFECTIVE)
def one(key):
    b, w = base[key], new[key]
    n = next(i for i in range(max(len(b), len(w))) if i >= len(b) or i >= len(w) or b[i] != w[i]) + 1
    camp, side = key.rsplit('_', 1)
    upto, before = trace(camp, side, n), trace(camp, side, n - 1)
    assert upto[:len(before)] == before, key  # deterministic: the n-1 run is a prefix
    eff_before = [l for l in before if any(k in l for k in EFFECTIVE)]
    eff_in = [l for l in upto[len(before):] if any(k in l for k in EFFECTIVE)]
    first = (eff_before + eff_in)[:1]
    if not first: return f'{key} first differing battle {n}: NO EFFECTIVE {change.upper()} EVENT -- UNATTRIBUTED'
    return (f'{key} first differing battle {n}: before it {len(eff_before)} effective ({kinds(eff_before)}); '
            f'in it {len(eff_in)} ({kinds(eff_in)}); first: {first[0]}')
changed = [k for k in base if base[k] != new.get(k)]
print(f'# {change}: {before_log} -> {after_log} (switches: {" ".join(switches) or "none"})')
print(f'{len(changed)} of {len(base)} runs differ')
with ThreadPoolExecutor(10) as ex:
    for line in ex.map(one, changed): print(line)
