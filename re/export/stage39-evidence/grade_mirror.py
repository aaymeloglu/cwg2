#!/usr/bin/env python3
"""Check: the original's side-absolute tier (00430da0: max(1,C)/max(1,U)) equals the port's player-relative
tier (turn.cpp computeBattleOutcome: own/enemy) for side 0, and 6 - port tier for side 1, over all VP pairs
0..N. Nudge excluded (both sides apply it +-1 symmetrically from the survivor's view)."""
def tier(r):
    return 1 if r > 4.0 else 2 if r > 2.0 else 3 if r >= 0.5 else 4 if r >= 0.25 else 5
N, bad = 600, 0
for c in range(N + 1):
    for u in range(N + 1):
        orig = tier(max(1, c) / max(1, u))
        p0 = tier(max(1, c) / max(1, u)); p1 = tier(max(1, u) / max(1, c))
        if orig != p0 or orig != 6 - p1: bad += 1
print("pairs", (N + 1) ** 2, "mismatches", bad)
