#!/bin/bash
# Headless sweep, every campaign x side in parallel, output in the s49 log's order.
# Usage: sweep_s51.sh <out.log> [header text]   (run from the worktree root)
set -u
OUT=$1; HDR=${2:-"# sweep"}
DATA=/Users/aaymeloglu/git/cwg2/iso/CWG2DATA
TMP=$(mktemp -d /private/tmp/claude-501/s/649021459164/scratchpad/sweep.XXXX)
STEMS=$(ls $DATA/CAMPAIGN/*.CMP | xargs -n1 basename | sed 's/\.CMP$//')
for c in $STEMS; do for s in 0 1; do echo "$c $s"; done; done |
  xargs -P 10 -n 2 sh -c './build/cwg2 --data '"$DATA"' --campaign $0 --side $1 --max-battles 64 > '"$TMP"'/$0_$1.txt 2>/dev/null'
{ echo "$HDR"; for c in $STEMS; do for s in 0 1; do echo "== ${c}_$s"; cat $TMP/${c}_$s.txt; done; done; } > "$OUT"
rm -rf "$TMP"
