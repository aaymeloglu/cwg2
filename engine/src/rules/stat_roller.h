#pragma once

#include <vector>

#include "rules/battle_state.h"
#include "rules/rng.h"

namespace cwg2 {

// 00466b80's mode argument: 0 subtracts (the decrements), 1 adds (the rest, dig-in and settle
// recoveries). The values are the original's: statDamageSuccessProbability's difficulty-2 arm tests
// `mode != 0`.
enum class StatDamageMode {
    kSubtract = 0,
    kAdd = 1,
};

// One 00466b80 call (Stage 16 T2; engineering decision 22): what it was asked to do and what it
// did. `n` includes the day-phase boost; a call the port skips (N <= 0, unresolved terrain) is
// recorded with n = 0 (the original calls 00466b80 with N = 0). The decrement sources (mode 0) are
// what CombatLog prints as DEC|; the recovery sources (mode 1: rest 004669a0/00466a80 sel 0, dig-in
// sel 1, the routed settle 00466e40/00466ff0) are only recorded when a caller passes a log.
enum class DecrementSource { kTerrain, kHotLead, kFoundBranch, kFormFatigue, kRest, kDigIn, kRallySettle, kRoutHealth };
struct DecrementRecord {
    int unitIdx = -1;
    DecrementSource source = DecrementSource::kTerrain;
    // Terrain: 00466730/00466870's severityClass (2 formation fatigue, 3 defender, 4 attacker);
    // found branch: 5 (004671a0/00467340's kind argument); hot-lead: 3/4 is the port's role
    // label only -- 004674e0/00467640 take no kind argument; recoveries: 0.
    int kind = 0;
    int stat = 7;   // 7 (org, +0x74) or 8 (health, +0x78)
    int n = 0;
    int p = 0;
    int before = 0;
    int after = 0;
    bool operator==(const DecrementRecord&) const = default;
};
using DecrementLog = std::vector<DecrementRecord>;

// 00466b80's per-point success percentage p: 65 at difficulty 0, 50 at 1; at 2,
// rearAttackBonus - 20 + round((leaderU7 * 2.0 [004ea1c0] + stat10 + stat11) * 0.25 [004ea238]).
// rearAttackBonus is 15 only when mode != 0 (466bd0..466bf0), `rearAttackEligible` and the other
// unit is in formation 1, else 0; every port caller passes false (S15-B16 WATCH: for the kAdd
// recoveries 0044acf0 is a unit lookup, not the combat opponent, so it can fire there). leaderU7 is
// leaderU7For (0044aed0's +0x6c); stat10/stat11 are roster +0x84/+0x88.
int statDamageSuccessProbability(int difficulty, StatDamageMode mode, bool rearAttackEligible, int stat10,
                                 int stat11, int leaderU7);

// 00466b80 (combat_DrlRollStatDamage), Stage 16 T2b, owner ruling 7: srand(0) at 466cb3 before the
// loop on EVERY call and difficulty path (466bf0 jumps there for difficulty != 2), then N calls of
// 004df000, the MSVC LCG (seed * 0x343fd + 0x269ec3, (seed >> 16) & 0x7fff; 4df005..4df026),
// counting rand % 100 < p (466cd4 `cmp edx, ebx; jge`: strict). A pure function of (N, p): the
// decrement is f(N, p) and nothing is drawn from the game's stream. The reseed's effect on the rest
// of the CRT stream is NOT ported (port bound 7, re/notes/rng.md).
int statRollValue(int i);             // the i-th rand() after srand(0) (0-based), before the % 100
int statRollSuccesses(int n, int p);  // f(n, p)
// f(n, p) applied in `mode`'s direction. `kSubtract` floor-clamps the result at 1 (combat.md's own
// "floor-clamp 1 on every write" port-rule); `kAdd` has no ceiling here (the FUN_00466640 cap is
// orders.cpp applyRestDigInCap).
int rollStatDamage(int currentValue, int n, int p, StatDamageMode mode);

// 00466cf0(unit, N, flag): the OTHER roller, used by 004671a0 for every kind but 5 (task-time pin R5). No
// srand: it counts the successes of N live draws from the CRT stream (`rand() % 100 < p`, strict; N = 0 draws
// nothing). p = 65 at difficulty 0 (466d40), 50 at 1, and round((stat10 + stat11) * 0.5) - 20 at 2 (the
// +15 needs flag != 0; every port caller passes 0).
int liveStatRollProbability(int difficulty, int stat10, int stat11);
int liveStatRollSuccesses(Rng& rng, int n, int p);

// What every caller of 00466b80 needs besides its own N: the difficulty (p,
// statDamageSuccessProbability), the 00466610 time-of-day boost (added to N when N > 0) and where
// to record the call (null: not recorded). Every member is set at the call site.
struct StatRollInputs {
    int difficulty;
    int timeOfDayBonus;
    DecrementLog* log;
};

// One 00466b80 call: unit `unitIdx`'s `stat` (&BattleUnit::stat7 org or stat8 health) moved by
// f(N, p) in `mode`'s direction, recorded in `log` when non-null. The one body every caller shares
// (terrain, hot-lead, found branch, formation fatigue, rest, dig-in, routed settle); each keeps
// only its own N.
void rollStatRecorded(BattleState& state, int unitIdx, int BattleUnit::*stat, int n, int p, StatDamageMode mode,
                      DecrementSource source, int kind, DecrementLog* log);

}  // namespace cwg2
