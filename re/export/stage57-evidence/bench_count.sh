#!/bin/bash
# #201 bench count: build with bench_instrument.patch applied, then run every campaign x side headless with
# CWG2_BENCH=1 and summarise the stderr lines. Usage: bench_count.sh <out.log>  (from the worktree root)
set -u
OUT=$1
DATA=/Users/aaymeloglu/git/cwg2/iso/CWG2DATA
TMP=$(mktemp -d)
STEMS=$(ls $DATA/CAMPAIGN/*.CMP | xargs -n1 basename | sed 's/\.CMP$//')
for c in $STEMS; do for s in 0 1; do echo "$c $s"; done; done |
  xargs -P 10 -n 2 sh -c 'CWG2_BENCH=1 ./build/cwg2 --data '"$DATA"' --campaign $0 --side $1 --max-battles 64 2> '"$TMP"'/$0_$1.err >/dev/null'
{
  echo "# campaign --side: reloads, benched in the next file's own records (max), benched in the army after each reload"
  for c in $STEMS; do for s in 0 1; do
    f=$TMP/${c}_$s.err
    echo "${c} $s: reloads=$(grep -c '^BENCH' $f) file_max=$(grep '^BENCH' $f | sed 's/.*file=\([0-9]*\).*/\1/' | sort -n | tail -1) after=[$(grep '^BENCH' $f | sed 's/.*after=//' | tr '\n' ' ')]"
  done; done
  echo; echo "# newly benched leaders (leader, his f18 org and its commander, the org he commanded before the reload)"
  for c in $STEMS; do for s in 0 1; do sed "s/^/${c}_$s /" $TMP/${c}_$s.err | grep NEWBENCH; done; done
} > "$OUT"
rm -rf "$TMP"
