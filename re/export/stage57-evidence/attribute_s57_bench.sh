#!/bin/bash
# #201 attribution: with s57trace_201.patch applied, run every campaign x side with CWG2_S57_TRACE=1 and
# report, per run, the RELEASE count at each reload (reload k precedes battle k+1) and the first battle
# whose sweep line differs between <old.log> (CWG2_S57_OLD201=1) and <new.log>.
# Usage: attribute_s57_bench.sh <old.log> <new.log> <out.log>   (from the worktree root)
set -u
OLD=$1; NEW=$2; OUT=$3
DATA=/Users/aaymeloglu/git/cwg2/iso/CWG2DATA
TMP=$(mktemp -d)
STEMS=$(ls $DATA/CAMPAIGN/*.CMP | xargs -n1 basename | sed 's/\.CMP$//')
for c in $STEMS; do for s in 0 1; do echo "$c $s"; done; done |
  xargs -P 10 -n 2 sh -c 'CWG2_S57_TRACE=1 ./build/cwg2 --data '"$DATA"' --campaign $0 --side $1 --max-battles 64 2> '"$TMP"'/$0_$1.err >/dev/null'
python3 - "$OLD" "$NEW" "$TMP" $STEMS > "$OUT" <<'PY'
import sys
old, new, tmp, stems = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
def runs(p):
    d, cur = {}, None
    for l in open(p):
        if l.startswith('== '): cur = l[3:].strip(); d[cur] = []
        elif cur: d[cur].append(l.rstrip('\n'))
    return d
o, n = runs(old), runs(new)
bad = 0
print('# run: first differing battle (none = identical); RELEASE per reload (reload k precedes battle k+1); verdict')
for c in stems:
    for s in (0, 1):
        k = f'{c}_{s}'
        rel = [int(l.split()[1]) for l in open(f'{tmp}/{k}.err') if l.startswith('RELEASE')]
        a, b = o[k], n[k]
        first = next((i + 1 for i, (x, y) in enumerate(zip(a, b)) if x != y), None)
        if first is None and len(a) != len(b): first = min(len(a), len(b)) + 1
        firstRel = next((i + 2 for i, r in enumerate(rel) if r), None)  # the battle after the first releasing reload
        if first is None: verdict = 'unchanged'
        elif firstRel is not None and firstRel <= first: verdict = f'attributed (first release before battle {firstRel})'
        else: verdict = 'UNATTRIBUTED'; bad += 1
        print(f'{k}: first diff battle {first}; RELEASE {rel}; {verdict}')
print(f'# unattributed runs: {bad}')
PY
rm -rf "$TMP"
