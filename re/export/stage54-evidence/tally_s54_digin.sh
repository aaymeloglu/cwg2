#!/bin/bash
# Tally the AI's Dig In / Rest gate results and its action-4 chain steps over every campaign x side (build with s54trace_digin.patch applied).
# Usage: tally_s54_digin.sh <out.log>   (from the worktree root)
OUT=$1; DATA=/Users/aaymeloglu/git/cwg2/iso/CWG2DATA; TMP=$(mktemp -d)
STEMS=$(ls $DATA/CAMPAIGN/*.CMP | xargs -n1 basename | sed 's/\.CMP$//')
for c in $STEMS; do for s in 0 1; do echo "$c $s"; done; done |
  xargs -P 10 -n 2 sh -c 'CWG2_S54_TRACE=1 ./build/cwg2 --data '"$DATA"' --campaign $0 --side $1 --max-battles 64 2>&1 >/dev/null | grep -E "^(DIGIN|REST|FORM|AICHAIN) " > '"$TMP"'/$0_$1.txt'
{ echo "# every campaign x side, the AI's Dig In / Rest applies by gate result (count, order, result)"
  cat $TMP/*.txt | grep -E "^(DIGIN|REST) " | sed -E 's/^(DIGIN|REST) .* -> (.*)$/\1 -> \2/' | sort | uniq -c | sort -rn
  echo "# the AI's action-4 chain steps (AICHAIN, none in a CWG2_S54_NOCHAIN build) and every formation change"
  cat $TMP/*.txt | grep -E "^AICHAIN " | awk '{print "AICHAIN", $NF}' | sort | uniq -c | sort -rn
  cat $TMP/*.txt | grep -E "^FORM " | sed -E 's/^FORM .* -> (.*)$/FORM -> \1/' | sort | uniq -c | sort -rn
  echo "# of which Dig In refused 'Already dug in' on a unit not routed (the original's executor, 00475b00 case 4, turns a dug-in unit's Dig In into Rest before the gate)"
  cat $TMP/*.txt | grep -c "^DIGIN .*routed=0 dug=1 -> Already dug in" ; } > "$OUT"
rm -rf "$TMP"
