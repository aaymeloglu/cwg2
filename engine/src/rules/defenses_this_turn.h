#pragma once

// Roster +0xcc, "defenses this turn" (BattleUnit::defensesThisTurn): its predicate and its
// writer (Stage 16 T2d; re/notes/combat.md "Stage 16 T2d"). Beside it, the same tails' +0xd4
// combat-counter step (Stage 41, #140).

#include <vector>

#include "gamedata/spread.h"
#include "rules/battle_state.h"
#include "rules/presentation.h"  // CombatDispatch

namespace cwg2 {

// FUN_00461fd0(defender, attacker) (461fd0..462184): does this attack count as a defense of
// `defenderIdx`? Classes are UNITTYPE "class" (+0x2c), s = 00475180 effective strength, read
// after the attack's fire:
//   1. defender and attacker both class 1 or 5: attacker s == 0 -> false; s_def / s_att <= 2.0
//      (4ea1c0) -> true; else fall through (46207a..4620e8).
//   2. the defender's weapon Range (+0x8c) > 1: attacker class 3 -> false; attacker s == 0 ->
//      false; s_def / s_att <= 2.0 -> true; else fall through (4620e9..46214f).
//   3. true iff the defender's class is 2, 3, 4 or 6 (462150..46217a).
// An attacker index outside [0, units] returns false (461fdb..461fe9).
bool defenseCountsThisTurn(const BattleState& state, int defenderIdx, int attackerIdx, const SpreadTable& unitTypes,
                           const SpreadTable& weapons);

// The wrapper tails' increment, six sites (0048aba0 48b766 and 48c35f, 0048c510 48d0fe and 48dd0a,
// 0048dee0 48e5b1, 0048e740 48f57f), one per path through a wrapper: after the attack's fire and
// resolution, for each defender slot != -1, `if (00461fd0(def, attacker)) roster[def]+0xcc++`.
// Every wrapper, ranged included. The 48dd0a loop (0048c510's exchange-2 tail) skips defenders
// whose out flag ([0x519e80 + 4i], set when exchange 1's 00464330 != 0) is set; the other five
// visit every slot. The function counts every defender it is given; resolveAttack passes the tail's
// list, which resolveMeleeAttack narrows for 48dd0a. CR 0xe (00492130 case 0xe, 492445, the binary's
// other +0xcc increment) has no live dispatch.
void recordDefensesThisTurn(BattleState& state, int attackerIdx, const std::vector<int>& defenders,
                            const SpreadTable& unitTypes, const SpreadTable& weapons);

// The wrapper tails' +0xd4 step (BattleUnit::combatCounter, #140): the twelve live writers, bytes in
// pins-writeback §2. Each tail visits the same defender slots as its +0xcc loop, then A0:
//   0048aba0 / 0048c510 (melee, both tails): each defender +2, A0 +2 (48b7a4/48b81b, 48c39d/48c414,
//     48d143/48d1bc, 48dd58/48ddd2);
//   0048dee0: each defender +1, A0 +2, ungated (48e5f3, 48e65e);
//   0048e740: only the defender at L18 (`rangedOpponentIdx`, the last that stood with weapon Range > 1;
//     -1 = 99999) +1 (48f5b3, 48f5c7); A0 +1 unless friendly fire ([0x4f9ef8], 48f663..48f677).
// Every visited slot is then capped at 40, whether or not it was raised (48f5ce..48f5e8 for a defender
// other than L18, 48f67e..48f698 for A0 under friendly fire). Order per unit: increment, cap, then the
// tail's delete (0046c670), so a removed slot keeps its post-increment count. There is no men or removal
// test: every slot in `defenders` is stepped, removed, pending or at 0 men.
// Port bound: L18 inherits the ranged morale loop's bound (re/notes/combat.md, "48f14a..48f24b"): a
// Range > 1 defender killed by the fire counts as broken in the port, so it is never L18 here, while the
// original may roll it unbroken (00463f20 has no +0xbc read; 4641b4 returns 0 before any strength
// term) and give it the +1, which the battle end writes to its org's f23.
void stepCombatCounters(BattleState& state, int attackerIdx, const std::vector<int>& defenders,
                        CombatDispatch dispatch, int rangedOpponentIdx, bool friendlyFire);

}  // namespace cwg2
