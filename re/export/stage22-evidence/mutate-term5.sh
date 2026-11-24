#!/bin/bash
# #66 mutation checks: each mutant edits one line of the new gate, rebuilds, runs the term5 tests.
# A mutant is KILLED when the tests fail. Run from the worktree root with a clean tree.
set -u
cd "$(dirname "$0")/../../.."
export CWG2_DATA=${CWG2_DATA:-/Users/aaymeloglu/git/cwg2/iso}
TAGS="[stage22],[stage16][defenses]"
run() {  # name file python-old python-new
    local name=$1 file=$2 old=$3 new=$4
    python3 - "$file" "$old" "$new" <<'PY' || { echo "$name: PATTERN MISSING"; return; }
import sys; p,o,n=sys.argv[1:]; s=open(p).read(); assert s.count(o)==1; open(p,'w').write(s.replace(o,n))
PY
    if ! ninja -C build cwg2_tests >/dev/null 2>&1; then echo "$name: BUILD FAILED"; git checkout -q -- "$file"; return; fi
    if ./build/cwg2_tests "$TAGS" >/dev/null 2>&1; then echo "$name: SURVIVED"; else echo "$name: KILLED"; fi
    git checkout -q -- "$file"
}
F=engine/src/rules/fire_terms.cpp
run slope-flip        $F '? -0.125 : -0.25' '? -0.25 : -0.25'
run side-test-flip    $F '(u.side == state.currentSide) == autoPlay' '(u.side != state.currentSide) == autoPlay'
run drop-difficulty   $F 'difficulty != 0 && unitIsComputers' 'unitIsComputers'
run seat-by-unit-side $F 'state.aiControlled[size_t(state.currentSide)]' 'state.aiControlled[size_t(u.side)]'
run ignore-autoplay   $F '== autoPlay;' '== false;'
run core-drops-diff   engine/src/rules/combat.cpp 'defensesThisTurnTerm(state, attacker, difficulty)' 'defensesThisTurnTerm(state, attacker, 0)'
run enemy-drops-diff  engine/src/rules/fire_estimate.cpp 'defensesThisTurnTerm(state, state.units[size_t(queriedIdx)], difficulty)' 'defensesThisTurnTerm(state, state.units[size_t(queriedIdx)], 0)'
ninja -C build cwg2_tests >/dev/null 2>&1 && echo "restored build OK"
