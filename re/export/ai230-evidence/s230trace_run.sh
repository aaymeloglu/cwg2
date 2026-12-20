#!/bin/bash
# Run every campaign x side headless, keep only S230TRACE stderr lines.
set -u
OUT=$1
DATA=/Users/aaymeloglu/git/cwg2/iso/CWG2DATA
STEMS=$(ls $DATA/CAMPAIGN/*.CMP | xargs -n1 basename | sed 's/\.CMP$//')
TMP=$(mktemp -d)
for c in $STEMS; do for s in 0 1; do echo "$c $s"; done; done |
  xargs -P 10 -n 2 sh -c './build/cwg2 --data '"$DATA"' --campaign $0 --side $1 --max-battles 64 2>&1 >/dev/null | grep S230TRACE > '"$TMP"'/$0_$1.txt'
cat $TMP/*.txt > "$OUT"; rm -rf "$TMP"
