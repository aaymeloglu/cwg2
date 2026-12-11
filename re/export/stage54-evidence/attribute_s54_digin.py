#!/usr/bin/env python3
"""Attribute the digin lane's sweep differences (Stage 54, #272). Needs a build with s54trace_digin.patch
(beside this script, lines marked S54TRACE; it applies at 424050b; the attribution log was taken at 5057565, where
#272 alone was in) applied: env CWG2_S54_OLD drops the gate conjuncts #272 added
(routed, dug in, MP 0 / MP short of full) and keeps the terrain test the port had; CWG2_S54_TRACE prints every
Dig In / Rest / Formation apply with its gate result, and every move and attack.
For each campaign/side whose sweep line changed, runs it to its first changed battle twice (old rule, new rule) and
checks: the old run reproduces the baseline sweep's lines, the new run the new sweep's, and the first differing
traced event is a Dig In or Rest the old rule allowed and the new rule refused for one of #272's conjuncts.
Usage: attribute_s54_digin.py BASELINE.log NEW.log > attribution.log   (from the worktree root)"""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
DATA = '/Users/aaymeloglu/git/cwg2/iso/CWG2DATA'
NEW_REASONS = ('Not enough movement points', 'Cannot dig in while routed', 'Already dug in',
               'Cannot rest while routed')
def parse(p):
    d, cur = {}, None
    for l in open(p):
        l = l.rstrip('\n')
        if l.startswith('== '): cur = l[3:]; d[cur] = []
        elif cur: d[cur].append(l)
    return d
base, new = parse(sys.argv[1]), parse(sys.argv[2])
changed = [k for k in base if base[k] != new.get(k)]
def run(camp, side, n, old):
    env = dict(os.environ, CWG2_S54_TRACE='1')
    if old: env['CWG2_S54_OLD'] = '1'
    p = subprocess.run(['./build/cwg2', '--data', DATA, '--campaign', camp, '--side', side, '--max-battles', str(n)],
                       env=env, capture_output=True, text=True)
    ev = [l for l in p.stderr.splitlines() if l.startswith(('DIGIN', 'REST', 'FORM', 'MOVE', 'ATTACK'))]
    return p.stdout.splitlines(), ev
def strip(l): return l.rsplit(' -> ', 1)[0] if l.startswith(('DIGIN', 'REST')) else l
def outcome(l):  # a refusal's reason is not an outcome: both rules refusing is the same event
    return strip(l) + (' -> ok' if l.endswith(' -> ok') else ' -> refused') if l.startswith(('DIGIN', 'REST')) else l
def attribute(key):
    camp, side = key.rsplit('_', 1)
    b, w = base[key], new[key]
    k = next(i for i in range(max(len(b), len(w))) if i >= len(b) or i >= len(w) or b[i] != w[i])
    n = k + 1  # battles up to and including the first changed line
    (oo, oe), (no, ne) = run(camp, side, n, True), run(camp, side, n, False)
    ok_old = oo[:n] == b[:n]
    ok_new = no[:n] == w[:n]
    i = 0
    while i < min(len(oe), len(ne)) and outcome(oe[i]) == outcome(ne[i]): i += 1
    o = oe[i] if i < len(oe) else '<end>'; m = ne[i] if i < len(ne) else '<end>'
    gate = (strip(o) == strip(m) and o.endswith(' -> ok') and any(m.endswith(' -> ' + r) for r in NEW_REASONS))
    verdict = 'ATTRIBUTED' if ok_old and ok_new and gate else 'UNATTRIBUTED'
    return (f'{key}: first changed sweep line {k} (battle {n}); old run reproduces baseline={ok_old}, '
            f'new run reproduces new sweep={ok_new}; first differing event #{i}\n  old: {o}\n  new: {m}\n  {verdict}')
with ThreadPoolExecutor(10) as ex:
    out = list(ex.map(attribute, changed))
print('# scope: each changed run is replayed only up to and including its first changed battle; later '
      'battles of that run are not compared.')
print(f'# {len(changed)} of {len(base)} runs changed')
for l in out: print(l)
print('# attributed:', sum('ATTRIBUTED' in l and 'UNATTRIBUTED' not in l for l in out), 'of', len(out))
