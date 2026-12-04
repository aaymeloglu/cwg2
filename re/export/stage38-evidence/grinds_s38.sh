#!/bin/zsh
# Stage 38 grinds: the Stage 29 set (re/export/stage29-evidence/grinds_s29.sh, 21 runs, unchanged so the
# 400-tick runs stay comparable), plus four Stage 38 groups (39 runs):
#   *-load : load only, then --endgame. The report shows the .SCF VP= seed before any half ends.
#   *-cas  : load only, then --casualty. The mid-battle report's "Value of Controlled Victory Hexes" at load,
#            so the first half-end's accrual can be checked against it (equal on a dawn/dusk/night half,
#            where drift is skipped; off by the drift on a day half).
#   *-long : --end-turn 1 --ai-ticks 20000 --endgame. The AI half runs to completion. The headless flags
#            reach at most one human half and one AI half (the --end-turn loop runs before the --ai-ticks
#            loop; T is inert in an AI half; update() is inert in a human half), so this is the furthest
#            any run gets. The --endgame grade is the synthetic turn-limit grade from the live totals
#            (BattleScreen::devOpenEndgameReport), not a real battle end.
#   *-flip-long : the template's ai0 seats with the seats swapped. Where first_player=0 the human half
#            ends first and the AI half second (two half-ends, one turn advance); in 2VICKS2 and 2VICKS5
#            (first_player=1) it puts the AI first instead (one half-end).
# usage: grinds_s38.sh <cwg2 binary> <out dir>
B=$1; O=$2; D=/Users/aaymeloglu/git/cwg2/iso/CWG2DATA
mkdir -p $O
g(){ n=$1; shift; $B --data $D "$@" > $O/$n.stdout 2> $O/$n.stderr; echo "exit=$?" > $O/$n.exit; }
a(){ n=$1; shift; $B --data $D "$@" --combat-log $O/$n.log --screenshot $O/$n.ppm > $O/$n.stdout 2> $O/$n.stderr; echo "exit=$?" > $O/$n.exit; }
# --- the Stage 29 set ---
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
# --- Stage 38: load-only seed reports ---
for s in 2VICKS2 HARDEE2 VICKS1 3VICKS2 BULL1 MALVER2 WASH2 2VICKS5 SHILOH1 MCDL1 GETTY1; do
  a $s-load --scenario $s --side 0 --endgame &
done
wait
for s in 2VICKS2 HARDEE2 VICKS1 3VICKS2 BULL1 MALVER2 WASH2 2VICKS5 SHILOH1 MCDL1 GETTY1; do
  a $s-cas --scenario $s --side 0 --casualty &
done
wait
# --- Stage 38: the AI half to completion, template seats ---
a 2VICKS2-ai0-long --scenario 2VICKS2 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 20000 --endgame &
a HARDEE2-ai0-long --scenario HARDEE2 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 20000 --endgame &
a VICKS1-ai1-long  --scenario VICKS1  --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
a 3VICKS2-ai1-long --scenario 3VICKS2 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
a BULL1-ai0-long   --scenario BULL1   --side 1 --ai-side 0 --end-turn 1 --ai-ticks 20000 --endgame &
a MALVER2-ai1-long --scenario MALVER2 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
wait
a WASH2-ai1-long   --scenario WASH2   --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
a 2VICKS5-ai0-long --scenario 2VICKS5 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 20000 --endgame &
a SHILOH1-ai0-long --scenario SHILOH1 --side 1 --ai-side 0 --end-turn 1 --ai-ticks 20000 --endgame &
a MCDL1-ai1-long   --scenario MCDL1   --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
a GETTY1-ai0-long  --scenario GETTY1  --side 1 --ai-side 0 --end-turn 1 --ai-ticks 20000 --endgame &
wait
# --- Stage 38: ai0 seats swapped (human half, then the AI half) ---
a 2VICKS2-flip-long --scenario 2VICKS2 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
a HARDEE2-flip-long --scenario HARDEE2 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
a BULL1-flip-long   --scenario BULL1   --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
a 2VICKS5-flip-long --scenario 2VICKS5 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
a SHILOH1-flip-long --scenario SHILOH1 --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
a GETTY1-flip-long  --scenario GETTY1  --side 0 --ai-side 1 --end-turn 1 --ai-ticks 20000 --endgame &
wait
