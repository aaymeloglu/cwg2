#pragma once

// The firepower terms 004654d0 / 00465830 (firePowerCore) and the fire estimates (00465b50,
// 00465df0, 00465a20) share: term1 (00466190), term3 (00466350), term5 (00466590). Moved out
// of combat.{h,cpp} (Stage 16 T2d, quality ledger "fire terms").

#include "gamedata/spread.h"
#include "rules/battle_state.h"

namespace cwg2 {

// FUN_00466190, firepower term1 (Stage 16 T2c, owner ruling 8a; oracle-fit F3), switched on
// the difficulty byte DAT_005f3df8 (466193 `cmp byte [0x5f3df8],0`):
//   0 (Beginner): (stat9 + 210.0) * 0.01 -- 4661ae fild +0x7c, 4661b2 + 210.0 (4ea368),
//     4661b8 * 0.01 (4ea200). Not stat8, as the port read before Stage 16.
//   any other:    (u6 + stat10 + stat11 + stat9) * 0.01, an integer sum with no bias --
//     4661cc 0044aed0(unit), 4661d9 its +0x68 slot (u6, LeaderInfluenceSlot::kMoraleBlend,
//     clamped [1, 99]), + roster +0x84, +0x88, +0x7c, 4661fe * 0.01.
// The one base term: firePowerCore's term1 and every fire estimate (00465b50, 00465df0,
// 00465a20 call the same address) read it here, with their entry point's difficulty.
// u6 comes from leaderInfluenceValue (the attached-org commander when there is one; its
// PORT BOUNDS block in combat.h, LeaderInfluenceSlot, lists what stays unported).
double fireEstimateBaseTerm(const BattleState& state, const BattleUnit& u, int difficulty);

// FUN_00466350's weapon-power term, param_3==0 branch, flat sub-case ONLY
// (Range<=1): the weapon's own "Power" column * 0.01. fire_estimate.cpp's
// own two wrappers (fireEstimateForOwnUnit/ForEnemyUnit) have no live
// target/distance concept at all (fire_estimate.h's own citation --
// `fireEstimateForOwnUnit` doesn't even take a target parameter), so THEIR
// call keeps this flat reading regardless of the queried unit's own weapon
// Range -- a documented, bounded simplification specific to that no-target
// call site, not a claim that FUN_00466350 itself is flat for Range>1
// (Wave 6 Task B closed that claim for firePowerCore's own term3, see
// `rangedWeaponPowerTerm` below and combat.md's own backlog item 1
// resolution note).
double weaponPowerTerm(const BattleUnit& u, const SpreadTable& weapons);

// FUN_00466350's weapon-power term, param_3==0 branch, FULL port (Wave 6
// Task B [RE FUN_00466350 raw disasm 0x466350-0x466490, decomp/
// 00466350_FUN_00466350.c] -- firePowerCore's own term3, forward round
// only; the return-fire round's `param_3==1` branch is the separate,
// unconditionally-flat "HandtoHand" reading firePowerCore already has
// inline, see its own citation there):
//   Range<=1 (melee AND "medium"/short) -> Power column * 0.01 (SAME
//     reading as the flat `weaponPowerTerm` above -- both branches of the
//     real function converge here at Range<=1, so no distance is needed).
//   Range>1 (true long-range/artillery), `distance` <= Range -> the
//     WEAPON.TXT "0".."15" per-distance column (named `std::to_string
//     (distance)`, RAW column value, distance is NOT distance-1 -- own
//     objdump read of FUN_00466350:26-27, the row-relative `+0x9c +
//     distance*4` offset the decompiler renders as a flattened weaponIdx*
//     0x37+distance multiply-add; corpus-verified against WEAPON.TXT's own
//     real "0".."15" headers and three real weapon rows' worth of values,
//     e.g. Napoleon SB id 303 Range 8 col "3"==12). UNSCALED -- no `*0.01`
//     anywhere in this branch, unlike the Range<=1 case above.
//   Range>1, `distance` > Range -> the Power column RAW/UNSCALED (the
//     SAME no-`*0.01` reading, just the flat column instead of an indexed
//     one) -- own disasm-verified reachable code in FUN_00466350 itself,
//     but LIKELY UNREACHABLE via any live call this port makes: every real
//     attack already passed the ladders' `withinWeaponReach`
//     `distance <= Range` legality gate before firePowerCore ever runs, so
//     no live `distance` this function receives should ever exceed the
//     firing unit's own Range. Implemented faithfully (not asserted away)
//     because FUN_00466350 itself has no such precondition -- a future
//     caller without that gate would still get the right number.
//   `distance` is unused entirely at Range<=1 (the flat branch reads it
//   never touches the caller-supplied value) -- callers may pass any
//   placeholder (0, an unresolved hexDistance, etc.) for a melee/short
//   attacker without consequence.
double rangedWeaponPowerTerm(const BattleUnit& attacker, const SpreadTable& weapons, int distance);

// FUN_004756e0, "this unit counts as the computer's" (combat.md "Stage 22"; raw 4756e0..475733):
// (unit.side == g_CurrentPlayer) == (g_AiAutoPlay != 0), g_AiAutoPlay being the current half's seat
// (state.aiControlled[currentSide]). Hot-seat (no seat) therefore names the NON-current side's units, and
// computer-vs-computer the current side's.
// PORT BOUND: 4756e0 first returns 0 when [0x4f2784] (g_NetPlayerCount) > 1, i.e. inside a modem/network/PBM
// session; the port has no network play, so that arm is not ported.
bool unitIsComputers(const BattleState& state, const BattleUnit& u);

// FUN_00466590, firepower term5 (Stage 16 T2d, owner ruling 8b; #66): the defenses-this-turn discount
// 1 + slope * min(BattleUnit::defensesThisTurn, 3) (4665a5 reads roster +0xcc, 4665ac..4665b1 caps it at 3
// from above only). slope is -0.125 (4665d4, 4ea378) when the difficulty byte is non-zero (4665b6) AND
// unitIsComputers (4665c0..4665ca), else -0.25 (4665f5, 4ea380); + 1.0 (4ea208). Read for the SHOOTER of
// firePowerCore (004654d0 4655e4, 00465830 465902) and the queried unit of the enemy fire estimate
// (00465df0 46611f); the other estimates do not call it. `difficulty`: DAT_005f3df8, the caller's.
double defensesThisTurnTerm(const BattleState& state, const BattleUnit& u, int difficulty);

}  // namespace cwg2
