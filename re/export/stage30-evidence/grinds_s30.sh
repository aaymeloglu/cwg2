#!/bin/zsh
# The Stage 16 set: 21 runs (the 7 T0 commands + the 14 Stage 16 ones,
# docs/superpowers/plans/2026-11-20-stage16-part-a-common-log-extraction-dispatch.md).
# usage: grinds_s30.sh <cwg2 binary> <out dir> [exec dir]
# Stage 30 (#119): the a runs take --exec-dir (default gamefiles/WIN95, the shipped aiprefs.txt);
# pass "none" as the third argument for the old no-file runs.
B=$1; O=$2; D=/Users/aaymeloglu/git/cwg2/iso/CWG2DATA; X=${3:-/Users/aaymeloglu/git/cwg2/gamefiles/WIN95}
if [[ $X == none ]]; then XA=(); else XA=(--exec-dir $X); fi
mkdir -p $O
g(){ n=$1; shift; $B --data $D "$@" > $O/$n.stdout 2> $O/$n.stderr; echo "exit=$?" > $O/$n.exit; }
a(){ n=$1; shift; $B --data $D $XA "$@" --combat-log $O/$n.log --screenshot $O/$n.ppm > $O/$n.stdout 2> $O/$n.stderr; echo "exit=$?" > $O/$n.exit; }
g HARDEE1-unit2021-seed1  --scenario HARDEE1 --grind-unit 2021 --grind-attacks 8 --grind-seed 1 &
g BULL1-unit1000-seed1    --scenario BULL1 --grind-unit 1000 --grind-attacks 5 --grind-seed 1 &
g KENNES1-unit2012-att1013-seed1   --scenario KENNES1  --grind-unit 2012 --grind-attacker 1013 --grind-attacks 8 --grind-seed 1 &
g KENNES1-unit2013-att1013-seed1   --scenario KENNES1  --grind-unit 2013 --grind-attacker 1013 --grind-attacks 8 --grind-seed 1 &
g 2VICKS1-unit2012-att1016-seed1   --scenario 2VICKS1  --grind-unit 2012 --grind-attacker 1016 --grind-attacks 8 --grind-seed 1 &
g 2FRED1-unit2036-att1010-seed1    --scenario 2FRED1   --grind-unit 2036 --grind-attacker 1010 --grind-attacks 8 --grind-seed 1 &
g 3VICKS3H-unit1001-att2001-seed1  --scenario 3VICKS3H --grind-unit 1001 --grind-attacker 2001 --grind-attacks 8 --grind-seed 1 &
g ANTI5-unit2010-att1000-seed1     --scenario ANTI5    --grind-unit 2010 --grind-attacker 1000 --grind-attacks 8 --grind-seed 1 &
wait
g HARDEE1-unit2021-seed1-charge    --scenario HARDEE1  --grind-unit 2021 --grind-attacks 8 --grind-seed 1 --grind-charge &
g ANTI5-unit2010-att1000-seed1-charge --scenario ANTI5 --grind-unit 2010 --grind-attacker 1000 --grind-attacks 8 --grind-seed 1 --grind-charge &
a 2VICKS2-ai0-end1 --scenario 2VICKS2 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400 &
a HARDEE2-ai0-end1 --scenario HARDEE2 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400 &
a VICKS1-ai1-end1  --scenario VICKS1  --side 0 --ai-side 1 --end-turn 1 --ai-ticks 400 &
wait
a 3VICKS2-ai1 --scenario 3VICKS2 --side 0 --ai-side 1 --ai-ticks 400 &
a BULL1-ai0 --scenario BULL1 --side 1 --ai-side 0 --ai-ticks 400 &
a MALVER2-ai1-end1 --scenario MALVER2 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 400 &
a WASH2-ai1-end1 --scenario WASH2 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 400 &
a 2VICKS5-ai0-end1 --scenario 2VICKS5 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400 &
a SHILOH1-ai0-end1 --scenario SHILOH1 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400 &
a MCDL1-ai1-end1   --scenario MCDL1   --side 0 --ai-side 1 --end-turn 1 --ai-ticks 400 &
a GETTY1-ai0-end1  --scenario GETTY1  --side 1 --ai-side 0 --end-turn 1 --ai-ticks 400 &
wait
